#pragma once

#include "OvenLink.h"
#include "Storage.h"
#include "DisplayRenderer.h"
#include "ButtonDebouncer.h"
#include "Buzzer.h"
#include "TempHistory.h"
#include <stdint.h>

#define UI_PERIOD_MS 30

// Menus, display, keys and buzzer. Used only by the UI task, which also owns the stored data.
class OvenUi {
public:
    OvenUi(OvenLink& oven, OvenData& data, DisplayRenderer& display, ButtonDebouncer& buttons,
           Buzzer& buzzer)
        : _oven(oven), _data(data), _display(display), _buttons(buttons), _buzzer(buzzer) {}

    // Shows a problem for a few seconds, as soon as the menu is visible. nullptr does nothing.
    void showMessage(const char* message);
    // One pass. Call every UI_PERIOD_MS.
    void update();

private:
    enum Menu : uint8_t {
        MENU_MAIN,
        MENU_RECIPE_LIST,
        MENU_RECIPE_ACTIONS,
        MENU_RECIPE_EDIT,
        MENU_RECIPE_RENAME,
        MENU_RECIPE_DELETE,
        MENU_BAKE_SETUP,
        MENU_SETTINGS,
        MENU_CALIB_SUBMENU,
        MENU_OFFSETS,
        MENU_CALIB_RESULTS,
        MENU_CALIB_INFO
    };
    enum ListPurpose : uint8_t { LIST_RUN, LIST_EDIT, LIST_CALIBRATE };
    // Keys pressed since the previous pass
    struct Keys {
        bool up, down, left, right, select;
        int step() const {
            return (up ? 1 : 0) - (down ? 1 : 0);
        }
    };

    OvenLink& _oven;
    OvenData& _data;
    DisplayRenderer& _display;
    ButtonDebouncer& _buttons;
    Buzzer& _buzzer;

    OvenStatus _status;
    Keys _keys = {};
    TempHistory _history;
    uint32_t _seenSteps = 0;
    uint32_t _seenResults = 0;
    uint32_t _sent = 0;      // commands sent
    uint32_t _waitUntil = 0; // ignore the keys until this many commands were handled
    OvenState _prevState = OVEN_IDLE;
    StopReason _prevReason = STOP_NONE;

    const char* _nextMessage = nullptr;
    const char* _message = "";
    int _messagePasses = 0;
    int _confirmPasses = 0; // time left to press S again to end a run
    bool _showPlot = false;

    Menu _menu = MENU_MAIN;
    int _menuCursor = 0;
    ListPurpose _listPurpose = LIST_RUN;
    int _recipeCursor = 0;
    int _actionCursor = 0;
    ReflowRecipe _edit = {};
    int _editIndex = -1; // recipe being changed, or -1 for a new one
    int _editField = 0;
    int _namePosition = 0;
    BakeSettings _bake = {};
    int _bakeField = 0;
    int _settingsField = 0;
    int _offsetField = 0;
    bool _offsetsChanged = false; // still to be sent to the control task
    int _calibCursor = 0;
    ReflowRecipe _calibRecipe = {};
    CalibData _calibResult = {};
    int _calibRamp = 0;
    int _calibReflow = 0;
    int _infoRecipe = 0;
    int _infoPage = 0;

    void readKeys();
    void handleResult(const OvenResult& result);
    bool send(OvenCommand& command);
    bool startRun(OvenCommandType type, const ReflowRecipe& recipe, int recipeIndex);
    void sendOffsets();

    void updateMenu();
    void mainMenu();
    void openMainItem();
    void openList(ListPurpose purpose);
    void recipeList();
    void recipeActions();
    void recipeEdit();
    void recipeRename();
    void recipeDelete();
    void bakeSetup();
    void settings();
    void calibSubmenu();
    void offsets();
    void calibResults();
    void calibInfo();
    void running();
    void calibrating();
    void stopped();
};
