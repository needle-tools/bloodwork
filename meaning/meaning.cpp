// Says what texts are about, as directions that can be compared. A program of its own, so the model's
// memory is gone as soon as nobody asks any more.
//
//   meaning MODEL.gguf [LAYERS ON THE GPU]
//
// Says how long a vector is (4 bytes). Then it reads texts, each after its length (4 bytes), and a
// length of 0xffffffff for "now": it answers all since the last one, in order, each with a scale
// (a float) and one signed byte for each number of the vector. Ends when nobody writes any more.
#include "llama.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#include <shellapi.h>
#endif

static const int LONGEST = 1024, AT_ONCE = 16, ROOM = 4096;

static bool take(void *to, size_t n) { return fread(to, 1, n, stdin) == n; }

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    std::string path = argv[1];
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    // 'argv' has lost letters that aren't in the system's own alphabet.
    if (wchar_t **words = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        path.resize(WideCharToMultiByte(CP_UTF8, 0, words[1], -1, nullptr, 0, nullptr, nullptr));
        WideCharToMultiByte(CP_UTF8, 0, words[1], -1, path.data(), (int)path.size(), nullptr, nullptr);
    }
#endif
    llama_log_set([](ggml_log_level level, const char *text, void *) { if (level == GGML_LOG_LEVEL_ERROR) fputs(text, stderr); }, nullptr);
    llama_backend_init();
    llama_model_params mp = llama_model_default_params();
    mp.n_gpu_layers = argc > 2 ? atoi(argv[2]) : 99;
    llama_model *model = llama_model_load_from_file(path.c_str(), mp);
    if (!model) return 1;
    llama_context_params cp = llama_context_default_params();
    cp.n_ctx = cp.n_batch = cp.n_ubatch = ROOM;
    cp.n_seq_max = AT_ONCE;
    cp.kv_unified = true;
    cp.embeddings = true;
    cp.pooling_type = LLAMA_POOLING_TYPE_MEAN;
    cp.n_threads = cp.n_threads_batch = 4;
    llama_context *ctx = llama_init_from_model(model, cp);
    if (!ctx) return 1;
    const llama_vocab *vocab = llama_model_get_vocab(model);
    const uint32_t dim = (uint32_t)llama_model_n_embd_out(model);
    fwrite(&dim, 4, 1, stdout);
    fflush(stdout);
    std::vector<std::vector<llama_token>> texts;
    llama_batch batch = llama_batch_init(ROOM, 0, 1);
    std::vector<int8_t> cells(dim);
    uint32_t n;
    while (take(&n, 4)) {
        if (n != 0xffffffffu) {
            if (n > 1u << 20) return 1;
            std::string text(n, 0);
            if (n && !take(text.data(), n)) return 0;
            std::vector<llama_token> t(n + 8);
            int32_t k = llama_tokenize(vocab, text.data(), (int32_t)n, t.data(), (int32_t)t.size(), true, true);
            t.resize(k > 0 ? k : 0);
            // Its end says that it's one.
            if (k > LONGEST) { llama_token last = t.back(); t.resize(LONGEST); t.back() = last; }
            texts.push_back(std::move(t));
            continue;
        }
        for (size_t from = 0; from < texts.size();) {
            batch.n_tokens = 0;
            size_t to = from;
            while (to < texts.size() && to - from < (size_t)AT_ONCE && batch.n_tokens + (int)texts[to].size() <= ROOM) {
                for (size_t i = 0; i < texts[to].size(); i++) {
                    int b = batch.n_tokens++;
                    batch.token[b] = texts[to][i];
                    batch.pos[b] = (llama_pos)i;
                    batch.n_seq_id[b] = 1;
                    batch.seq_id[b][0] = (llama_seq_id)(to - from);
                    batch.logits[b] = 1;
                }
                to++;
            }
            if (llama_memory_t memory = llama_get_memory(ctx)) llama_memory_clear(memory, true);
            bool fine = batch.n_tokens > 0 && llama_encode(ctx, batch) == 0;
            for (size_t i = from; i < to; i++) {
                const float *v = fine && !texts[i].empty() ? llama_get_embeddings_seq(ctx, (llama_seq_id)(i - from)) : nullptr;
                float most = 0, scale = 0;
                double sum = 0;
                for (uint32_t d = 0; v && d < dim; d++) most = std::fmax(most, std::fabs(v[d]));
                for (uint32_t d = 0; d < dim; d++) { cells[d] = most > 0 ? (int8_t)std::lround(v[d] / most * 127) : 0; sum += (double)cells[d] * cells[d]; }
                if (sum > 0) scale = (float)(1 / std::sqrt(sum));
                fwrite(&scale, 4, 1, stdout);
                fwrite(cells.data(), 1, dim, stdout);
            }
            from = to;
        }
        texts.clear();
        fflush(stdout);
    }
    // The system takes everything back faster than the library does.
    fflush(stdout);
    _Exit(0);
}
