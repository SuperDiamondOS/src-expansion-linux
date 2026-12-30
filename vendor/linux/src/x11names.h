/* The atoms every X11 server has from the start (1 to 68), and colour names. */
static const char atom_names[] = "PRIMARY\0SECONDARY\0ARC\0ATOM\0BITMAP\0CARDINAL\0COLORMAP\0CURSOR\0CUT_BUFFER0\0CUT_BUFFER1\0CUT_BUFFER2\0CUT_BUFFER3\0"
    "CUT_BUFFER4\0CUT_BUFFER5\0CUT_BUFFER6\0CUT_BUFFER7\0DRAWABLE\0FONT\0INTEGER\0PIXMAP\0POINT\0RECTANGLE\0RESOURCE_MANAGER\0RGB_COLOR_MAP\0"
    "RGB_BEST_MAP\0RGB_BLUE_MAP\0RGB_DEFAULT_MAP\0RGB_GRAY_MAP\0RGB_GREEN_MAP\0RGB_RED_MAP\0STRING\0VISUALID\0WINDOW\0WM_COMMAND\0WM_HINTS\0"
    "WM_CLIENT_MACHINE\0WM_ICON_NAME\0WM_ICON_SIZE\0WM_NAME\0WM_NORMAL_HINTS\0WM_SIZE_HINTS\0WM_ZOOM_HINTS\0MIN_SPACE\0NORM_SPACE\0MAX_SPACE\0"
    "END_SPACE\0SUPERSCRIPT_X\0SUPERSCRIPT_Y\0SUBSCRIPT_X\0SUBSCRIPT_Y\0UNDERLINE_POSITION\0UNDERLINE_THICKNESS\0STRIKEOUT_ASCENT\0"
    "STRIKEOUT_DESCENT\0ITALIC_ANGLE\0X_HEIGHT\0QUAD_WIDTH\0WEIGHT\0POINT_SIZE\0RESOLUTION\0COPYRIGHT\0NOTICE\0FONT_NAME\0FAMILY_NAME\0"
    "FULL_NAME\0CAP_HEIGHT\0WM_CLASS\0WM_TRANSIENT_FOR\0";
static const struct { const char* name; u32 rgb; } color_names[] = {
    {"black", 0}, {"white", 0xffffff}, {"red", 0xff0000}, {"green", 0x00ff00}, {"blue", 0x0000ff}, {"yellow", 0xffff00}, {"cyan", 0x00ffff}, {"magenta", 0xff00ff},
    {"gray", 0xbebebe}, {"grey", 0xbebebe}, {"lightgray", 0xd3d3d3}, {"lightgrey", 0xd3d3d3}, {"darkgray", 0xa9a9a9}, {"darkgrey", 0xa9a9a9}, {"dimgray", 0x696969}, {"dimgrey", 0x696969},
    {"slategray", 0x708090}, {"slategrey", 0x708090}, {"darkslategray", 0x2f4f4f}, {"darkslategrey", 0x2f4f4f}, {"lightslategray", 0x778899}, {"lightslategrey", 0x778899}, {"gainsboro", 0xdcdcdc}, {"whitesmoke", 0xf5f5f5},
    {"navy", 0x000080}, {"navyblue", 0x000080}, {"midnightblue", 0x191970}, {"royalblue", 0x4169e1}, {"steelblue", 0x4682b4}, {"skyblue", 0x87ceeb}, {"lightskyblue", 0x87cefa}, {"deepskyblue", 0x00bfff}, {"dodgerblue", 0x1e90ff},
    {"lightblue", 0xadd8e6}, {"lightsteelblue", 0xb0c4de}, {"powderblue", 0xb0e0e6}, {"cornflowerblue", 0x6495ed}, {"cadetblue", 0x5f9ea0}, {"mediumblue", 0x0000cd}, {"darkblue", 0x00008b}, {"slateblue", 0x6a5acd}, {"aliceblue", 0xf0f8ff},
    {"darkgreen", 0x006400}, {"forestgreen", 0x228b22}, {"seagreen", 0x2e8b57}, {"mediumseagreen", 0x3cb371}, {"lightgreen", 0x90ee90}, {"palegreen", 0x98fb98}, {"limegreen", 0x32cd32}, {"springgreen", 0x00ff7f}, {"olivedrab", 0x6b8e23}, {"darkolivegreen", 0x556b2f},
    {"turquoise", 0x40e0d0}, {"aquamarine", 0x7fffd4}, {"lightcyan", 0xe0ffff}, {"darkcyan", 0x008b8b}, {"gold", 0xffd700}, {"goldenrod", 0xdaa520}, {"darkgoldenrod", 0xb8860b}, {"lightyellow", 0xffffe0}, {"khaki", 0xf0e68c}, {"beige", 0xf5f5dc}, {"wheat", 0xf5deb3}, {"tan", 0xd2b48c},
    {"orange", 0xffa500}, {"darkorange", 0xff8c00}, {"orangered", 0xff4500}, {"tomato", 0xff6347}, {"coral", 0xff7f50}, {"salmon", 0xfa8072}, {"brown", 0xa52a2a}, {"firebrick", 0xb22222}, {"maroon", 0xb03060}, {"darkred", 0x8b0000}, {"chocolate", 0xd2691e}, {"sienna", 0xa0522d}, {"peru", 0xcd853f},
    {"pink", 0xffc0cb}, {"lightpink", 0xffb6c1}, {"hotpink", 0xff69b4}, {"deeppink", 0xff1493}, {"violet", 0xee82ee}, {"plum", 0xdda0dd}, {"orchid", 0xda70d6}, {"purple", 0xa020f0}, {"darkviolet", 0x9400d3}, {"blueviolet", 0x8a2be2}, {"lavender", 0xe6e6fa}, {"thistle", 0xd8bfd8},
    {"ivory", 0xfffff0}, {"snow", 0xfffafa}, {"linen", 0xfaf0e6}, {"antiquewhite", 0xfaebd7}, {"floralwhite", 0xfffaf0}, {"mintcream", 0xf5fffa}, {"azure", 0xf0ffff}, {"bisque", 0xffe4c4}, {"moccasin", 0xffe4b5}, {"cornsilk", 0xfff8dc}, {"seashell", 0xfff5ee}, {"honeydew", 0xf0fff0},
};
