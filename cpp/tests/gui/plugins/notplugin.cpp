// cpp/tests/gui/plugins/notplugin.cpp
// Obična deljena biblioteka bez PluginFactory-ja: Plugin Manager mora da objasni grešku.
extern "C" int aw_test_answer() {
    return 42;
}
