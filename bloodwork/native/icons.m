// The icons on the map, as one row of white pictures.
#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <ImageIO/ImageIO.h>
#import <QuickLookThumbnailing/QuickLookThumbnailing.h>
#include <string.h>

static NSString *const ICONS[] = {
    @"<g fill='white'><path d='M10.8 2 3 6.5v9l3-1.7V9.9l4.7 2.7V18l-3.4-2-3 1.8L12 22l7.7-4.2-3-1.8-3.4 2v-5.4L18 9.9v3.9l3 1.7v-9L13.2 2v3.4l3.4 2L12 10l-4.6-2.6 3.4-2z'/></g>", // project-unity
    @"<g fill='white'><path d='M12 1 15 3.8 14.2 20.5 12 23 9.8 20.5 9 3.8Z'/><path d='M4 9l2.6 2.2L6.3 17 4.7 19 2.2 17 1.5 11Z'/><path d='M20 6l2.5 2-1 7.8-2.5 2.4-1.6-2.2V8Z'/></g>", // project-needle
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M3 3 21 8 8 21Z'/><path d='m12 5.5 2.5 9-9-2.5Z'/></g>", // project-three
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M3 12h18'/><path d='M12 3c5 4.5 5 13.5 0 18-5-4.5-5-13.5 0-18z'/><circle cx='12' cy='12' r='9'/></g>", // project-web
    @"<g fill='white'><path d='M2 13c4.2 2.7 7.1 3.3 10.1 1.9C9.4 13 6 9.1 4.1 6c3.4 2.8 6.8 5 10 6.1C12 10.3 9.7 7.7 8.6 5.2c2.9 2.6 5.8 4.4 8.4 5.4.4-2.7-.4-5.1-1.5-7.3 4.5 2.9 6.3 7 4.8 11.6 1.1 1.6 1.8 3.4 1.4 5.1-1.6-2.6-3.5-1.8-5.2-.9C11 22.2 4.3 18.4 2 13z'/></g>", // project-swift
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M9 15.5v-7h4a2 2 0 0 1 0 4H9m4 0 2.3 3'/><path d='m12 2 2.2 1.8 2.9-.3 1 2.7 2.4 1.5-.3 2.9L22 12l-1.8 1.4.3 2.9-2.4 1.5-1 2.7-2.9-.3L12 22l-2.2-1.8-2.9.3-1-2.7-2.4-1.5.3-2.9L2 12l1.8-1.4-.3-2.9 2.4-1.5 1-2.7 2.9.3z'/></g>", // project-rust
    @"<g fill='white'><path d='M12 2l9 5v10l-9 5-9-5V7zM8 16h2.3v-4.9l3.6 4.9H16V8h-2.3v4.9L10.1 8H8z'/></g>", // project-node
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M12 3c2 2 9 4.5 9 11 0 4.5-4 6-9 6s-9-1.5-9-6c0-6.5 7-9 9-11z'/><circle cx='9' cy='13' r='0.6'/><circle cx='15' cy='13' r='0.6'/></g>", // project-bun
    @"<g fill='white'><path d='M12 2c-4.7 0-5.8 1.5-5.8 4.3v1.1h6.5V9H5.3C3 9 2 11 2 13.6c0 2.4 1.3 4 3.4 4H7v-2.9c0-2.4 1.5-3.3 3.6-3.3h3.8c1.8 0 2.8-.9 2.8-2.8V6.4C17.2 3.6 15.9 2 12 2zm-2.5 5a1.2 1.2 0 1 1 0-2.4 1.2 1.2 0 0 1 0 2.4z'/><path d='M12 22c4.7 0 5.8-1.5 5.8-4.3v-1.1h-6.5V15h7.4c2.3 0 3.3-2 3.3-4.6 0-2.4-1.3-4-3.4-4v2.2c0 2.9-1.6 4.3-4.2 4.3h-3.8c-1.2 0-2.1.4-2.1 1.9v3.5C8.5 21 9.7 22 12 22zm2.5-5a1.2 1.2 0 1 1 0 2.4 1.2 1.2 0 0 1 0-2.4z'/></g>", // project-python
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M20 7a6 6 0 1 0 1 7v-2h-4'/><path d='M3 8h3.5M2 12h4M4 16h3'/></g>", // project-go
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M13 6a7 7 0 1 0 0 12'/><path d='M14.5 12h7m-3.5-3.5v7'/></g>", // project-native
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M3 5h4v14H3z'/><path d='M11 5h3.5v14H11z'/><path d='m18.5 5 2.5 13'/></g>", // project-library
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M9 19c-5 1.5-5-2.5-7-3 m14 6v-3.87a3.37 3.37 0 0 0-.94-2.61c3.14-.35 6.44-1.54 6.44-7A5.44 5.44 0 0 0 20 4.77 5.07 5.07 0 0 0 19.91 1S18.73.65 16 2.48a13.38 13.38 0 0 0-7 0C6.27.65 5.09 1 5.09 1A5.07 5.07 0 0 0 5 4.77a5.44 5.44 0 0 0-1.5 3.78c0 5.42 3.3 6.61 6.44 7A3.37 3.37 0 0 0 9 18.13V22'/></g>", // github
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M22 13.29l-3.33-10a.42.42 0 0 0-.14-.18.38.38 0 0 0-.22-.11.39.39 0 0 0-.23.07.42.42 0 0 0-.14.18l-2.26 6.67H8.32L6.1 3.26a.42.42 0 0 0-.14-.18.39.39 0 0 0-.23-.07.38.38 0 0 0-.22.11.42.42 0 0 0-.14.18L2 13.29a.74.74 0 0 0 .27.83L12 21l9.69-6.88a.71.71 0 0 0 .31-.83Z'/></g>", // gitlab
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4.5 10A7.5 7.5 0 0 1 19.5 10M8.8 12q3.2 3 6.4 0'/><path d='m10.5 20.5-2.8 1L3 19l-1-3.1 2-.8 2 1.8 1.8-.7 2.2 2.5m3.5 1.8 2.8 1L21 19l1-3.1-2-.8-2 1.8-1.8-.7-2.2 2.5'/><circle cx='9' cy='8.3' r='0.6'/><circle cx='15' cy='8.3' r='0.6'/></g>", // huggingface
    @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M6 3v12'/><path d='M18 9a9 9 0 0 1-9 9'/><circle cx='6' cy='3' r='2'/><circle cx='18' cy='6' r='2'/><circle cx='6' cy='21' r='2'/></g>", // git
    @"<g fill='none' stroke='white' stroke-width='2.45' stroke-linecap='round' stroke-linejoin='round'><path d='M20 21v-2a4 4 0 0 0-4-4H8a4 4 0 0 0-4 4v2'/><circle cx='12' cy='7' r='4'/></g>", // user
};

// The rest of the window's icons, by name.
static const struct { NSString *__unsafe_unretained name; int box; NSString *__unsafe_unretained body; } GLYPHS[] = {
    { @"overview", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='8.500' cy='8.800' r='5.300'/><circle cx='17' cy='16.800' r='3.700'/><circle cx='6.800' cy='18.700' r='1.900'/></g>" },
    { @"disk", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4.500 6.500a7.500 3 0 1 1 15 0a7.500 3 0 0 1-15 0v11a7.500 3 0 0 0 15 0v-11M4.500 12a7.500 3 0 0 0 15 0'/></g>" },
    { @"gear", 20, @"<g fill='none' stroke='white' stroke-width='1.5' stroke-linecap='round' stroke-linejoin='round'><path d='M8.37 1.96L11.63 1.96L11.80 3.96L12.99 4.46L14.53 3.17L16.83 5.47L15.54 7.01L16.04 8.20L18.04 8.37L18.04 11.63L16.04 11.80L15.54 12.99L16.83 14.53L14.53 16.83L12.99 15.54L11.80 16.04L11.63 18.04L8.37 18.04L8.20 16.04L7.01 15.54L5.47 16.83L3.17 14.53L4.46 12.99L3.96 11.80L1.96 11.63L1.96 8.37L3.96 8.20L4.46 7.01L3.17 5.47L5.47 3.17L7.01 4.46L8.20 3.96z'/><circle cx='10' cy='10' r='2.7'/></g>" },
    { @"theme", 20, @"<g fill='none' stroke='white' stroke-width='1.65' stroke-linecap='round' stroke-linejoin='round'><path d='M10 2a8 8 0 1 1 0 16a8 8 0 1 1 0-16v16M7 4v12M4.5 6v8'/></g>" },
    { @"sidebar", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 5h16v14H4z'/><path d='M9 5v14'/></g>" },
    { @"details", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 5h16v14H4z'/><path d='M15 5v14'/></g>" },
    { @"search", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='10.500' cy='10.500' r='6'/><path d='M15 15l5 5'/></g>" },
    { @"maponly", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 8.500V5h4M16 5h4v3.500M20 15.500V19h-4M8 19H4v-3.500'/></g>" },
    { @"restore", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 9h4.500V5M15.500 5v4H20M20 15h-4.500v4M8.500 19v-4H4'/></g>" },
    { @"chevron", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M9 5l7 7-7 7'/></g>" },
    { @"back", 24, @"<g fill='none' stroke='white' stroke-width='2.2' stroke-linecap='round' stroke-linejoin='round'><path d='M15 5l-7 7 7 7'/></g>" },
    { @"chevron-down", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M5 9l7 7 7-7'/></g>" },
    { @"shape", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 4h7v9H4zM4 17h7v3H4z'/><circle cx='17.500' cy='7.500' r='3.500'/><circle cx='17.500' cy='17' r='3'/></g>" },
    { @"density", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 4.500h16M4 11h16M4 15.500h16M4 19h16'/></g>" },
    { @"filter", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 6h16M7 12h10M10 18h4'/></g>" },
    { @"package", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M12 3l8 4.5v9L12 21l-8-4.5v-9zM4 7.5l8 4.5 8-4.5M12 12v9'/></g>" },
    { @"folder", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M3 6.5h6.500l2 2.500H21v10.500H3z'/></g>" },
    { @"uses", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><circle cx='6.500' cy='17.500' r='3'/><path d='M9.500 14.500L20 4M12.500 4H20v7.500'/></g>" },
    { @"used-by", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><circle cx='6.500' cy='17.500' r='3'/><path d='M20 4L11 13M11 6v7h7'/></g>" },
    { @"changed", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><path d='M4 20l1-4.500L16.500 4 20 7.500 8.500 19zM14 6.500l3.500 3.500'/></g>" },
    { @"grew", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><path d='M12 20V5M5.500 11.500L12 5l6.500 6.500'/></g>" },
    { @"shrank", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><path d='M12 4v15M5.500 12.500L12 19l6.500-6.500'/></g>" },
    { @"file", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M6 3h8l4 4v14H6zM14 3v4h4M9 12h6M9 16h6'/></g>" },
    { @"isolate", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='12' cy='12' r='3.5'/><path d='M4 8V4h4M16 4h4v4M20 16v4h-4M8 20H4v-4'/></g>" },
    { @"sound", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 9.5v5h3.5L12 18.5v-13L7.500 9.500z'/><path d='M15.500 9a4.200 4.200 0 0 1 0 6M18 6.500a7.800 7.800 0 0 1 0 11'/></g>" },
    { @"mute", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 9.5v5h3.5L12 18.5v-13L7.500 9.500z'/><path d='M16 9.500l5 5M21 9.500l-5 5'/></g>" },
    { @"camera", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 8h3.500L9 5.500h6L16.500 8H20v11H4z'/><circle cx='12' cy='13.300' r='3.300'/></g>" },
    { @"rescan", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M19.500 12a7.500 7.500 0 1 1-2.300-5.400M19.500 4v4.500H15'/></g>" },
    { @"play", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M8 5.500l10 6.500-10 6.500z'/></g>" },
    { @"pause", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M8.500 5.500v13M15.500 5.500v13'/></g>" },
    { @"live", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M8.300 15.700a5.200 5.200 0 0 1 0-7.400M15.700 8.300a5.200 5.200 0 0 1 0 7.400M5.300 18.700a9.500 9.500 0 0 1 0-13.400M18.700 5.300a9.500 9.500 0 0 1 0 13.400'/><circle cx='12' cy='12' r='1.300' fill='white'/></g>" },
    { @"clock", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='12' cy='12' r='8'/><path d='M12 7.500V12l3.200 2'/></g>" },
    { @"close", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M6 6l12 12M18 6L6 18'/></g>" },
    { @"check", 16, @"<g fill='none' stroke='white' stroke-width='2.2' stroke-linecap='round' stroke-linejoin='round'><path d='M3 8.5l3.2 3.2L13 4.8'/></g>" },
    { @"outside", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M10 5H5v14h14v-5M14 4h6v6M20 4l-9 9'/></g>" },
    { @"eye", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M2.500 12C5 7.500 8.300 5.500 12 5.500s7 2 9.500 6.500c-2.500 4.500-5.800 6.500-9.500 6.500S5 16.500 2.500 12z'/><circle cx='12' cy='12' r='2.800'/></g>" },
    { @"save", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M12 4v11M7 10.500l5 5 5-5M5 20h14'/></g>" },
    { @"undo", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M8.500 4.500L4 9l4.500 4.500M4 9h10a5.500 5.500 0 0 1 0 11h-3'/></g>" },
    { @"run", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><path d='M5 6.500l5.500 5.500L5 17.500M13 18h6.500'/></g>" },
    { @"test", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M9.500 3.500v6L4.500 18a1.700 1.700 0 0 0 1.500 2.500h12a1.700 1.700 0 0 0 1.500-2.500l-5-8.500v-6M8 3.500h8M7.300 14.500h9.400'/></g>" },
    { @"build", 24, @"<g transform='rotate(40 12 12)' fill='white' stroke='white' stroke-linecap='round' stroke-linejoin='round'><path stroke-width='1.600' d='M5.500 4h13v5h-13z'/><path stroke-width='3' d='M12 11.500v9'/></g>" },
    { @"web", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='12' cy='12' r='8.500'/><path d='M3.500 12h17M12 3.500c5 5 5 12 0 17M12 3.500c-5 5-5 12 0 17'/></g>" },
    { @"new", 24, @"<g fill='none' stroke='white' stroke-width='2.2' stroke-linecap='round' stroke-linejoin='round'><path d='M12 4.500v15M4.500 12h15'/></g>" },
    { @"gone", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4.500 6.500h15M9 6.500V4h6v2.500M6.500 6.500l1 13.500h9l1-13.500M10 10.500v6M14 10.500v6'/></g>" },
    { @"commit", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><circle cx='12' cy='12' r='3.800'/><path d='M2.500 12h5.700M15.800 12h5.700'/></g>" },
    { @"push", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><path d='M12 20V8M6.500 13.500L12 8l5.500 5.500M5 4h14'/></g>" },
    { @"helper", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='12' cy='5.500' r='2.500'/><circle cx='5.500' cy='18' r='2.500'/><circle cx='18.500' cy='18' r='2.500'/><path d='M12 8v4M5.500 15.500V12h13v3.500'/></g>" },
    { @"data", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M5 6a7 2.700 0 1 1 14 0a7 2.700 0 0 1-14 0v12a7 2.700 0 0 0 14 0V6M5 12a7 2.700 0 0 0 14 0'/></g>" },
    { @"failed", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M12 4L2.800 20h18.400zM12 10v4.500M12 17.200v.1'/></g>" },
    { @"key", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='7.500' cy='16.500' r='4'/><path d='M10.500 13.500L19.500 4.500M15 9l3.500 3.500M18 6l2 2'/></g>" },
    { @"before", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M18 6l-9 6 9 6zM6 6v12'/></g>" },
    { @"after", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M6 6l9 6-9 6zM18 6v12'/></g>" },
    { @"results", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='6.500' cy='12' r='3'/><circle cx='18.500' cy='5.500' r='1.800'/><circle cx='18.500' cy='12' r='1.800'/><circle cx='18.500' cy='18.500' r='1.800'/><path d='M9.300 10.600L16.900 6.400M9.700 12h7M9.300 13.400L16.900 17.600'/></g>" },
    { @"layers", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M12 3.500L20.500 8L12 12.500L3.500 8zM3.500 12.200L12 16.700l8.500-4.500M3.500 16.300L12 20.800l8.500-4.500'/></g>" },
    { @"rounds", 24, @"<g fill='none' stroke='white' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><path d='M9 6.500h11M9 12h11M9 17.500h11M4.500 6.500h.1M4.500 12h.1M4.500 17.500h.1'/></g>" },
    { @"all", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><circle cx='7' cy='8' r='3'/><circle cx='17' cy='8' r='3'/><circle cx='12' cy='17' r='3'/></g>" },
    { @"code", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M8.5 7L3.5 12l5 5M15.5 7l5 5-5 5'/></g>" },
    { @"picture", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 4.5h16v15H4zM4.5 17l4.5-5 4 4.500 2.500-2.500 4 4'/><circle cx='15.5' cy='8.8' r='1.4'/></g>" },
    { @"film", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M3.500 5h17v14h-17zM10 9.200v5.600l4.800-2.800z'/></g>" },
    { @"note", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M9 17.500V5.500l10-2v12'/><circle cx='6.5' cy='17.5' r='2.5'/><circle cx='16.5' cy='15.5' r='2.5'/></g>" },
    { @"letters", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 7V4.500h16V7M12 4.500v15M9 19.500h6'/></g>" },
    { @"archive", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M3.500 4.500h17V9h-17zM5 9v10.500h14V9M10 13h4'/></g>" },
    { @"wrap", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M4 6h16M4 12h13a3 3 0 0 1 0 6h-4M15 15.500L12.500 18l2.500 2.500M4 18h4.500'/></g>" },
    // From lobe-icons, see THIRD-PARTY.txt.
    { @"agent-claude", 24, @"<g fill='white' fill-rule='evenodd'><path d='M4.709 15.955l4.72-2.647.08-.23-.08-.128H9.2l-.79-.048-2.698-.073-2.339-.097-2.266-.122-.571-.121L0 11.784l.055-.352.48-.321.686.06 1.52.103 2.278.158 1.652.097 2.449.255h.389l.055-.157-.134-.098-.103-.097-2.358-1.596-2.552-1.688-1.336-.972-.724-.491-.364-.462-.158-1.008.656-.722.881.06.225.061.893.686 1.908 1.476 2.491 1.833.365.304.145-.103.019-.073-.164-.274-1.355-2.446-1.446-2.49-.644-1.032-.17-.619a2.97 2.97 0 01-.104-.729L6.283.134 6.696 0l.996.134.42.364.62 1.414 1.002 2.229 1.555 3.03.456.898.243.832.091.255h.158V9.01l.128-1.706.237-2.095.23-2.695.08-.76.376-.91.747-.492.584.28.48.685-.067.444-.286 1.851-.559 2.903-.364 1.942h.212l.243-.242.985-1.306 1.652-2.064.73-.82.85-.904.547-.431h1.033l.76 1.129-.34 1.166-1.064 1.347-.881 1.142-1.264 1.7-.79 1.36.073.11.188-.02 2.856-.606 1.543-.28 1.841-.315.833.388.091.395-.328.807-1.969.486-2.309.462-3.439.813-.042.03.049.061 1.549.146.662.036h1.622l3.02.225.79.522.474.638-.079.485-1.215.62-1.64-.389-3.829-.91-1.312-.329h-.182v.11l1.093 1.068 2.006 1.81 2.509 2.33.127.578-.322.455-.34-.049-2.205-1.657-.851-.747-1.926-1.62h-.128v.17l.444.649 2.345 3.521.122 1.08-.17.353-.608.213-.668-.122-1.374-1.925-1.415-2.167-1.143-1.943-.14.08-.674 7.254-.316.37-.729.28-.607-.461-.322-.747.322-1.476.389-1.924.315-1.53.286-1.9.17-.632-.012-.042-.14.018-1.434 1.967-2.18 2.945-1.726 1.845-.414.164-.717-.37.067-.662.401-.589 2.388-3.036 1.44-1.882.93-1.086-.006-.158h-.055L4.132 18.56l-1.13.146-.487-.456.061-.746.231-.243 1.908-1.312-.006.006z'/></g>" },
    { @"agent-codex", 24, @"<g fill='white' fill-rule='evenodd'><path d='M9.205 8.658v-2.26c0-.19.072-.333.238-.428l4.543-2.616c.619-.357 1.356-.523 2.117-.523 2.854 0 4.662 2.212 4.662 4.566 0 .167 0 .357-.024.547l-4.71-2.759a.797.797 0 00-.856 0l-5.97 3.473zm10.609 8.8V12.06c0-.333-.143-.57-.429-.737l-5.97-3.473 1.95-1.118a.433.433 0 01.476 0l4.543 2.617c1.309.76 2.189 2.378 2.189 3.948 0 1.808-1.07 3.473-2.76 4.163zM7.802 12.703l-1.95-1.142c-.167-.095-.239-.238-.239-.428V5.899c0-2.545 1.95-4.472 4.591-4.472 1 0 1.927.333 2.712.928L8.23 5.067c-.285.166-.428.404-.428.737v6.898zM12 15.128l-2.795-1.57v-3.33L12 8.658l2.795 1.57v3.33L12 15.128zm1.796 7.23c-1 0-1.927-.332-2.712-.927l4.686-2.712c.285-.166.428-.404.428-.737v-6.898l1.974 1.142c.167.095.238.238.238.428v5.233c0 2.545-1.974 4.472-4.614 4.472zm-5.637-5.303l-4.544-2.617c-1.308-.761-2.188-2.378-2.188-3.948A4.482 4.482 0 014.21 6.327v5.423c0 .333.143.571.428.738l5.947 3.449-1.95 1.118a.432.432 0 01-.476 0zm-.262 3.9c-2.688 0-4.662-2.021-4.662-4.519 0-.19.024-.38.047-.57l4.686 2.71c.286.167.571.167.856 0l5.97-3.448v2.26c0 .19-.07.333-.237.428l-4.543 2.616c-.619.357-1.356.523-2.117.523zm5.899 2.83a5.947 5.947 0 005.827-4.756C22.287 18.339 24 15.84 24 13.296c0-1.665-.713-3.282-1.998-4.448.119-.5.19-.999.19-1.498 0-3.401-2.759-5.947-5.946-5.947-.642 0-1.26.095-1.88.31A5.962 5.962 0 0010.205 0a5.947 5.947 0 00-5.827 4.757C1.713 5.447 0 7.945 0 10.49c0 1.666.713 3.283 1.998 4.448-.119.5-.19 1-.19 1.499 0 3.401 2.759 5.946 5.946 5.946.642 0 1.26-.095 1.88-.309a5.96 5.96 0 004.162 1.713z'/></g>" },
    { @"agent-opencode", 24, @"<g fill='white' fill-rule='evenodd'><path d='M16 6H8v12h8V6zm4 16H4V2h16v20z'/></g>" },
    { @"agent-pi", 24, @"<g fill='white' fill-rule='evenodd'><path d='M1 1h16.5v11H12v5.5H6.5V23H1V1zm5.5 5.5V12H12V6.5H6.5z'/><path d='M17.5 12H23v11h-5.5V12z'/></g>" },
    { @"skill", 24, @"<g fill='none' stroke='white' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='M12 6.500C10 5 7 4.500 3.500 4.500v13.500c3.500 0 6.500.5 8.500 2 2-1.500 5-2 8.500-2V4.500C17 4.500 14 5 12 6.500zM12 6.500V20'/></g>" },
    { @"mark-plate", 24, @"<rect x='1' y='1' width='22' height='22' rx='6' fill='white'/>" },
    { @"mark-glass", 24, @"<g fill='none' stroke='white' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'><path d='m15.9 15.9 3.2 3.2'/><circle cx='10.9' cy='10.9' r='6.1'/></g>" },
    { @"mark-cell", 24, @"<circle cx='9.4' cy='9' r='1.45' fill='white'/>" },
    { @"mark-cell2", 24, @"<circle cx='12.8' cy='12.2' r='1.75' fill='white'/>" },
};

// The ui draws symbols by name. Names that start with "bloodwork." are these; a number is one of the map's.
static NSImage *find_icon(NSString *name) {
    NSString *ours = @"bloodwork.";
    if (![name hasPrefix:ours]) return nil;
    name = [name substringFromIndex:ours.length];
    int box = 24;
    NSString *body = nil;
    if ([name integerValue] > 0 || [name isEqual:@"0"]) {
        NSUInteger i = (NSUInteger)name.integerValue;
        if (i < sizeof ICONS / sizeof *ICONS) body = ICONS[i];
    }
    for (size_t i = 0; !body && i < sizeof GLYPHS / sizeof *GLYPHS; i++) if ([GLYPHS[i].name isEqual:name]) { body = GLYPHS[i].body; box = GLYPHS[i].box; }
    if (!body) return nil;
    NSString *svg = [NSString stringWithFormat:@"<svg xmlns='http://www.w3.org/2000/svg' width='%d' height='%d' viewBox='0 0 %d %d'>%@</svg>", box, box, box, box, body];
    return [[NSImage alloc] initWithData:[svg dataUsingEncoding:NSUTF8StringEncoding]];
}
// How wide a line gets, in the fonts the ui draws with, and in ones like them as long as there's no window.
extern float ui_text_drawn_width(const uint8_t *text, uint64_t len, float size, uint32_t face);
enum { FACE_REGULAR = 0, FACE_MEDIUM = 1, FACE_MONO = 4 }; // as ui_linux.h numbers them
static float width_in(const uint8_t *text, uint64_t len, NSFont *font) {
    NSString *s = [[NSString alloc] initWithBytes:text length:len encoding:NSUTF8StringEncoding];
    return s && font ? (float)[s sizeWithAttributes:@{ NSFontAttributeName: font }].width : 0;
}
float bloodwork_text_width(const uint8_t *text, uint64_t len, float size, bool mono) {
    const float w = ui_text_drawn_width(text, len, size, mono ? FACE_MONO : FACE_REGULAR);
    if (w >= 0) return w;
    @autoreleasepool { return width_in(text, len, mono ? CFBridgingRelease(CTFontCreateUIFontForLanguage(kCTFontUIFontUserFixedPitch, size, NULL)) : [NSFont systemFontOfSize:size]); }
}
float bloodwork_strong_width(const uint8_t *text, uint64_t len, float size) {
    const float w = ui_text_drawn_width(text, len, size, FACE_MEDIUM);
    if (w >= 0) return w;
    @autoreleasepool { return width_in(text, len, [NSFont systemFontOfSize:size weight:NSFontWeightMedium]); }
}

extern NSImage *(*ui_named_icon)(NSString *name);
NSImage *bloodwork_icon(NSString *name) { return find_icon([@"bloodwork." stringByAppendingString:name]); }

__attribute__((constructor)) static void offer_icons(void) { ui_named_icon = find_icon; }

// Fills `alpha` (`tile * count` wide, `tile` high) with how much each pixel is covered. Returns the count.
uint32_t bloodwork_icons(uint8_t *alpha, uint32_t tile, uint32_t room) {
    uint32_t count = sizeof ICONS / sizeof *ICONS;
    if (count > room) return 0;
    size_t w = (size_t)tile * count;
    uint8_t *rgba = calloc(w * tile, 4);
    if (!rgba) abort();
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef cg = CGBitmapContextCreate(rgba, w, tile, 8, w * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    @autoreleasepool {
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:NO];
        for (uint32_t i = 0; i < count; i++) {
            NSString *svg = [NSString stringWithFormat:@"<svg xmlns='http://www.w3.org/2000/svg' width='%u' height='%u' viewBox='0 0 24 24'>%@</svg>", tile, tile, ICONS[i]];
            NSImage *image = [[NSImage alloc] initWithData:[svg dataUsingEncoding:NSUTF8StringEncoding]];
            [image drawInRect:NSMakeRect(tile * i + 2, 2, tile - 4, tile - 4)];
        }
        [NSGraphicsContext restoreGraphicsState];
    }
    for (size_t i = 0; i < w * tile; i++) alpha[i] = rgba[i * 4 + 3];
    CGContextRelease(cg);
    CGColorSpaceRelease(space);
    free(rgba);
    return count;
}

// Draws letters into the places of an atlas, `across` wide, that says how much each point is covered. A
// letter that's twice as wide takes two places.
void bloodwork_letters(uint8_t *atlas, uint32_t across, uint32_t slot_w, uint32_t slot_h, uint32_t first, const uint32_t *codes, uint64_t count) {
    @autoreleasepool {
        // As big as makes its letters 0.4 of a row wide.
        NSFont *font = CFBridgingRelease(CTFontCreateUIFontForLanguage(kCTFontUIFontUserFixedPitch, 100, NULL));
        const CGFloat step = [@"0" sizeWithAttributes:@{ NSFontAttributeName: font }].width;
        font = [NSFont fontWithDescriptor:font.fontDescriptor size:100 * 0.4 * slot_h / step];
        NSDictionary *look = @{ NSFontAttributeName: font, NSForegroundColorAttributeName: NSColor.whiteColor };
        const size_t w = slot_w * 2, h = slot_h;
        uint8_t *rgba = malloc(w * h * 4);
        if (!rgba) abort();
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGContextRef cg = CGBitmapContextCreate(rgba, w, h, 8, w * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:NO];
        const CGFloat base = (slot_h - (font.ascender - font.descender)) / 2 - font.descender;
        uint32_t slot = first;
        for (uint64_t i = 0; i < count; i++) {
            const uint32_t c = codes[i];
            const bool wide = (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF)
                || (c >= 0xFE30 && c <= 0xFE6F) || (c >= 0xFF00 && c <= 0xFF60) || (c >= 0x1F300 && c <= 0x1FAFF) || (c >= 0x20000 && c <= 0x3FFFD);
            const size_t cells = wide ? 2 : 1;
            // It doesn't start in the last place of a row.
            if (wide && slot % (across / slot_w) == across / slot_w - 1) slot++;
            const size_t left = slot % (across / slot_w), top = slot / (across / slot_w);
            slot += (uint32_t)cells;
            NSString *s = [[NSString alloc] initWithBytes:&c length:4 encoding:NSUTF32LittleEndianStringEncoding];
            if (!s) continue;
            memset(rgba, 0, w * h * 4);
            NSAttributedString *text = [[NSAttributedString alloc] initWithString:s attributes:look];
            CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)text);
            const CGFloat width = CTLineGetTypographicBounds(line, NULL, NULL, NULL), room = slot_w * cells, most = 0.4 * slot_h * cells;
            // One from another font may be wider than its place.
            const CGFloat fit = width > most * 1.08 ? most / width : 1;
            CGContextSaveGState(cg);
            CGContextTranslateCTM(cg, (room - width * fit) / 2, base);
            CGContextScaleCTM(cg, fit, fit);
            CGContextSetTextPosition(cg, 0, 0);
            CTLineDraw(line, cg);
            CGContextRestoreGState(cg);
            CFRelease(line);
            for (size_t y = 0; y < h; y++) for (size_t x = 0; x < (size_t)room; x++) {
                atlas[(top * slot_h + y) * across + left * slot_w + x] = rgba[(y * w + x) * 4 + 3];
            }
        }
        [NSGraphicsContext restoreGraphicsState];
        CGContextRelease(cg); CGColorSpaceRelease(space); free(rgba);
    }
}

typedef struct { uint8_t *data; uint32_t w, h; } Shot;

// Reads a picture, or what the system shows for a file, to at most `most` points a side. Gives a handle
// for the map and the picture's own size, or 0. Slow, so not for the ui's thread.
static uint64_t shot_of(NSString *name, NSData *data_, bool any, uint64_t most, float *size) {
    const int MOST = most > 2048 ? 2048 : (int)most;
    @autoreleasepool {
        NSURL *url = name ? [NSURL fileURLWithPath:name] : nil;
        CGImageRef image = NULL;
        NSImage *drawing = nil;
        CGFloat w = 0, h = 0;
        const bool svg = name && [name.pathExtension.lowercaseString isEqualToString:@"svg"];
        if (svg) {
            drawing = [[NSImage alloc] initWithContentsOfURL:url];
            w = drawing.size.width; h = drawing.size.height;
        } else if (any) {
            QLThumbnailGenerationRequest *ask = [[QLThumbnailGenerationRequest alloc] initWithFileAtURL:url size:CGSizeMake(MOST / 2, MOST / 2) scale:2 representationTypes:QLThumbnailGenerationRequestRepresentationTypeThumbnail];
            dispatch_semaphore_t done = dispatch_semaphore_create(0);
            __block CGImageRef got = NULL;
            [QLThumbnailGenerator.sharedGenerator generateBestRepresentationForRequest:ask completionHandler:^(QLThumbnailRepresentation *r, NSError *e) {
                (void)e;
                if (r) got = CGImageRetain(r.CGImage);
                dispatch_semaphore_signal(done);
            }];
            if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 4 * NSEC_PER_SEC)) != 0) { [QLThumbnailGenerator.sharedGenerator cancelRequest:ask]; return 0; }
            image = got;
        } else {
            CGImageSourceRef source = data_ ? CGImageSourceCreateWithData((__bridge CFDataRef)data_, NULL) : CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
            if (!source) return 0;
            NSDictionary *about = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, NULL));
            w = [about[(__bridge NSString *)kCGImagePropertyPixelWidth] doubleValue]; h = [about[(__bridge NSString *)kCGImagePropertyPixelHeight] doubleValue];
            NSDictionary *how = @{ (__bridge NSString *)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (__bridge NSString *)kCGImageSourceCreateThumbnailWithTransform: @YES, (__bridge NSString *)kCGImageSourceThumbnailMaxPixelSize: @(MOST) };
            image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)how);
            CFRelease(source);
            // Turned upright by its own data.
            if (image && (CGImageGetWidth(image) > CGImageGetHeight(image)) != (w > h)) { const CGFloat t = w; w = h; h = t; }
        }
        if (image && (w <= 0 || any)) { w = CGImageGetWidth(image); h = CGImageGetHeight(image); }
        if ((!image && !drawing) || w <= 0 || h <= 0) { CGImageRelease(image); return 0; }
        // A drawing is sharp at any size.
        const CGFloat fit = drawing ? MOST / fmax(w, h) : fmin(1, MOST / fmax(w, h));
        const size_t pw = (size_t)fmax(1, round(w * fit)), ph = (size_t)fmax(1, round(h * fit));
        Shot *p = malloc(sizeof *p);
        uint8_t *data = calloc(pw * ph, 4);
        if (!p || !data) abort();
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef cg = CGBitmapContextCreate(data, pw, ph, 8, pw * 4, space, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
        CGContextSetInterpolationQuality(cg, kCGInterpolationHigh);
        if (image) CGContextDrawImage(cg, CGRectMake(0, 0, pw, ph), image);
        else {
            [NSGraphicsContext saveGraphicsState];
            NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:cg flipped:NO];
            [drawing drawInRect:NSMakeRect(0, 0, pw, ph)];
            [NSGraphicsContext restoreGraphicsState];
        }
        CGContextRelease(cg); CGColorSpaceRelease(space); CGImageRelease(image);
        *p = (Shot){ data, (uint32_t)pw, (uint32_t)ph };
        size[0] = (float)w; size[1] = (float)h;
        return (uint64_t)(uintptr_t)p;
    }
}

uint64_t bloodwork_picture_read(const uint8_t *path, uint64_t len, bool any, uint64_t most, float *size, uint64_t room) {
    if (room < 2) return 0;
    @autoreleasepool {
        NSString *name = [[NSString alloc] initWithBytes:path length:len encoding:NSUTF8StringEncoding];
        return name ? shot_of(name, nil, any, most, size) : 0;
    }
}

// The same for a picture that isn't in a file of its own.
uint64_t bloodwork_picture_of(const uint8_t *bytes, uint64_t len, float *size, uint64_t room) {
    if (room < 2 || !len) return 0;
    @autoreleasepool { return shot_of(nil, [NSData dataWithBytes:bytes length:len], false, 2048, size); }
}

void bloodwork_picture_drop(uint64_t handle);
// A small picture as a square of colours, not multiplied by how clear they are. It's in the middle when it isn't square.
uint64_t bloodwork_small_icon(const uint8_t *bytes, uint64_t len, uint64_t side, uint8_t *out, uint64_t room) {
    if (!len || !side || side > 512 || room < side * side * 4) return 0;
    float size[2] = { 0 };
    Shot *p = (Shot *)(uintptr_t)bloodwork_picture_of(bytes, len, size, 2);
    if (!p) return 0;
    memset(out, 0, side * side * 4);
    const double fit = (double)side / (p->w > p->h ? p->w : p->h), left = (side - p->w * fit) / 2, top = (side - p->h * fit) / 2;
    for (uint64_t y = 0; y < side; y++) for (uint64_t x = 0; x < side; x++) {
        // The average of all points that fall into this one.
        const double x0 = fmax(0, (x - left) / fit), x1 = fmin(p->w, (x + 1 - left) / fit), y0 = fmax(0, (y - top) / fit), y1 = fmin(p->h, (y + 1 - top) / fit);
        double sum[4] = { 0 }, all = 0;
        for (uint32_t j = (uint32_t)y0; j < y1 && j < p->h; j++) for (uint32_t i = (uint32_t)x0; i < x1 && i < p->w; i++) {
            const double part = (fmin(i + 1, x1) - fmax(i, x0)) * (fmin(j + 1, y1) - fmax(j, y0));
            if (part <= 0) continue;
            for (int c = 0; c < 4; c++) sum[c] += part * p->data[((size_t)j * p->w + i) * 4 + c];
            all += part;
        }
        if (all <= 0 || sum[3] <= 0) continue;
        uint8_t *to = out + (y * side + x) * 4;
        for (int c = 0; c < 3; c++) to[c] = (uint8_t)fmin(255, sum[c] * 255 / sum[3] + 0.5);
        to[3] = (uint8_t)fmin(255, sum[3] / all + 0.5);
    }
    bloodwork_picture_drop((uint64_t)(uintptr_t)p);
    return 1;
}
