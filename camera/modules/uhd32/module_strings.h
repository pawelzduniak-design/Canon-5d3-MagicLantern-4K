static char __module_string_a_name [] MODULE_STRINGS_SECTION = "Name";
static char __module_string_a_value[] MODULE_STRINGS_SECTION = "UHD with the fast sensor clock: test, version 8.0";
static char __module_string_b_name [] MODULE_STRINGS_SECTION = "Author";
static char __module_string_b_value[] MODULE_STRINGS_SECTION = "Magic Lantern community";
static char __module_string_c_name [] MODULE_STRINGS_SECTION = "License";
static char __module_string_c_value[] MODULE_STRINGS_SECTION = "GPL";
static char __module_string_d_name [] MODULE_STRINGS_SECTION = "Summary";
static char __module_string_d_value[] MODULE_STRINGS_SECTION = "Experiment: 3840x2160 raw video with the sensor clock at 29.5 and 32 MHz (5D3 1.2.3)";
static char __module_string_e_name [] MODULE_STRINGS_SECTION = "Description";
static char __module_string_e_value[] MODULE_STRINGS_SECTION =
    "EXPERIMENT: writes clock registers of the sensor path.\n"
    "Adds 'UHD32: record 1 min 4K' to the Debug menu.\n"
    "With the crop_rec preset 'UHD 1:1 x5 (clock /12)' and\n"
    "RAW video lossless it switches the sensor to GPClk1\n"
    "and records 3840x2160: 10 s at 29.5 MHz (22.13 fps)\n"
    "with a Huffman table fitted to the picture, 10 s more\n"
    "with the last rows of every frame copied as they are\n"
    "instead of compressed, then 60 s at 32 MHz (23.97\n"
    "fps) with both; 10 bit if 12 bit is too much for the\n"
    "cards. The clips with Canon's table (recorded on the\n"
    "camera on 2026-12-03) are under 'UHD32 start at'.\n"
    "A clip ends at the first frame compressed too late.\n"
    "The clock is put back before every LiveView pause and\n"
    "at once when frames stop. Scans of the raw frame\n"
    "memory, frame dumps U6_*.RAW on the CF card; version\n"
    "8: the raw capture frame by frame in the log.\n"
    "'UHD32 preview fix': crop_rec's values for Canon's\n"
    "live picture (the one HDMI shows). They spoil the\n"
    "raw frame: a run switches them off while it records.\n"
    "'UHD32 start at': the clip a run starts with.\n"
    "Result in UHD32.LOG. Does nothing until started.\n"
    "Needs the mlv_lite and crop_rec of the same package.\n"
    "5D Mark III firmware 1.2.3 only.\n"
    "\n"
;
static char __module_string_f_name [] MODULE_STRINGS_SECTION = "Build date";
static char __module_string_f_value[] MODULE_STRINGS_SECTION = "2026-12-03";

#define MODULE_STRINGS() \
  MODULE_STRINGS_START() \
    MODULE_STRING(__module_string_a_name, __module_string_a_value) \
    MODULE_STRING(__module_string_b_name, __module_string_b_value) \
    MODULE_STRING(__module_string_c_name, __module_string_c_value) \
    MODULE_STRING(__module_string_d_name, __module_string_d_value) \
    MODULE_STRING(__module_string_e_name, __module_string_e_value) \
    MODULE_STRING(__module_string_f_name, __module_string_f_value) \
  MODULE_STRINGS_END()
