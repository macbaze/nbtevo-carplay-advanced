// The ids of src/entrynav2/menu/CarPlayMenu.xml that src/entrynav2/cpmentry.cpp uses: states, actions, models. The XML is parsed by the car
// and does not change for reasons of the code: these values follow it. Plain constants, no includes (the plugin is built without
// any system header).
#ifndef CARPLAY_ADVANCED_ENTRYNAV2_MENU_RHMI_IDS_HPP
#define CARPLAY_ADVANCED_ENTRYNAV2_MENU_RHMI_IDS_HPP

#define CP_MENU_STATE 10         // the app's page (hmiState)
#define CP_HANDLER_FOCUS 1       // as bmw::PluginApp::addHandler(state, kind, ...) takes it

// focusEvents: the entry row's action opens the menu page through this event (the HMI does not open it by itself)
#define CP_EV_OPEN_MENU 51     // -> CP_MENU_STATE

// raActions: the entry row's, then one per checkbox
#define CP_ACT_ENTRY 2
#define CP_ACT_GPS 26          // the checkbox "Send car positioning data to CarPlay"
#define CP_ACT_HUD_TEST 25    // the button "Test picture in the HUD"
#define CP_ACT_DIRECTIONS 21
#define CP_ACT_FILL 22
#define CP_ACT_BLINK 23
#define CP_ACT_HUD_DEBUG 24

// raBoolModels: one per checkbox
#define CP_MODEL_DIRECTIONS 34
#define CP_MODEL_FILL 38
#define CP_MODEL_BLINK 42
#define CP_MODEL_HUD_DEBUG 46
#define CP_MODEL_GPS 48

#endif
