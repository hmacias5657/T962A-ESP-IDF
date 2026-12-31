#include "OvenUi.h"
#include "AITuner.h"
#include "RecipeCalibration.h"
#include "RecipeList.h"
#include <algorithm>
#include <cmath>
#include <stdio.h>

static const int MESSAGE_PASSES = 3000 / UI_PERIOD_MS;
static const int RECIPE_FIELDS = 8;

static int wrap(int value, int count) {
    return (value + count) % count;
}

void OvenUi::showMessage(const char* message) {
    if (message)
        _nextMessage = message;
}

void OvenUi::readKeys() {
    // Keys without a function in the current screen are dropped, so that they cannot act later
    _keys = {_buttons.isPressed(PIN_BTN_F1_UP), _buttons.isPressed(PIN_BTN_F2_DOWN),
             _buttons.isPressed(PIN_BTN_F3_LEFT), _buttons.isPressed(PIN_BTN_F4_RIGHT),
             _buttons.isPressed(PIN_BTN_S_SELECT)};
    _buttons.clearAllPresses();
}

void OvenUi::update() {
    _buttons.update();
    _buzzer.update();

    const bool stopPressed = _buttons.isPressed(PIN_ESTOP);
    if (stopPressed)
        _oven.emergencyStop();
    readKeys();

    _status = _oven.status();
    // The latch decides, because it acts before the control task can report the stop
    if (_oven.isStopped())
        _status.state = OVEN_STOPPED;
    else if (_status.state == OVEN_STOPPED)
        _status.state = OVEN_IDLE;

    if (_status.controlSteps != _seenSteps) {
        _seenSteps = _status.controlSteps;
        _history.push(_status.telemetry.actualTemp);
    }
    if (_status.result.count != _seenResults) {
        _seenResults = _status.result.count;
        handleResult(_status.result);
    }

    if (_status.state == OVEN_STOPPED) {
        const bool worse = _prevState == OVEN_STOPPED && _status.stopReason > _prevReason;
        // After a restart the screen shows the reason, without an alarm
        const bool stoppedNow = _prevState != OVEN_STOPPED && _status.stopReason != STOP_RESTART;
        if (stopPressed || worse || stoppedNow)
            _buzzer.play(BUZZER_ESTOP_ALARM);
        _menu = MENU_MAIN;
    } else if (_prevState == OVEN_STOPPED) {
        _buzzer.stop();
    }
    _prevReason = _status.stopReason;

    // A key pressed for the previous screen must not act in this one. After a command, wait until
    // it was carried out.
    const bool waiting = (int32_t)(_waitUntil - _status.commandsHandled) > 0;
    if (_status.state != _prevState || waiting)
        _keys = {};
    if (_status.state != _prevState) {
        _prevState = _status.state;
        _confirmPasses = 0;
        _showPlot = false;
    }

    sendOffsets();
    _display.setUseFahrenheit(_data.settings.useFahrenheit);
    switch (_status.state) {
        case OVEN_IDLE:
            updateMenu();
            break;
        case OVEN_REFLOW:
        case OVEN_BAKE:
            running();
            break;
        case OVEN_CALIBRATION:
            calibrating();
            break;
        case OVEN_STOPPED:
            stopped();
            break;
    }
}

void OvenUi::handleResult(const OvenResult& result) {
    _buzzer.play(BUZZER_CYCLE_COMPLETE);
    if (result.calibration) {
        _calibResult = result.calib;
        calibratedTimes(_calibRecipe, _calibResult.heatRate, _calibRamp, _calibReflow);
        _menu = MENU_CALIB_RESULTS;
    } else if (result.tuned && result.recipeIndex >= 0 && result.recipeIndex < _data.recipeCount) {
        ReflowRecipe& recipe = _data.recipes[result.recipeIndex];
        for (int z = 0; z < PID_ZONES; z++)
            recipe.heaterGains[z] = result.heaterGains[z];
        recipe.tuneSeq = _data.calibSeq;
        showMessage(saveSettings(_data));
    }
}

bool OvenUi::send(OvenCommand& command) {
    if (!_oven.send(command))
        return false;
    _sent++;
    if (command.type != CMD_SET_OFFSETS)
        _waitUntil = _sent;
    return true;
}

bool OvenUi::startRun(OvenCommandType type, const ReflowRecipe& recipe, int recipeIndex) {
    if (_status.startBlockedBy) {
        showMessage(_status.startBlockedBy);
        return false;
    }
    OvenCommand command = {};
    command.type = type;
    command.recipe = recipe;
    command.recipeIndex = recipeIndex;
    command.calib = _data.calib;
    if (!send(command))
        return false;
    _history.clear();
    return true;
}

void OvenUi::sendOffsets() {
    if (!_offsetsChanged)
        return;
    OvenCommand command = {};
    command.type = CMD_SET_OFFSETS;
    command.offsets[0] = _data.settings.tc1Offset;
    command.offsets[1] = _data.settings.tc2Offset;
    _offsetsChanged = !send(command);
}

// --- Menus ---

void OvenUi::updateMenu() {
    if (_nextMessage) {
        _message = _nextMessage;
        _nextMessage = nullptr;
        _messagePasses = MESSAGE_PASSES;
    }
    if (_messagePasses > 0) {
        _messagePasses--;
        _display.renderMessage(_message);
        return;
    }
    switch (_menu) {
        case MENU_MAIN:
            mainMenu();
            break;
        case MENU_RECIPE_LIST:
            recipeList();
            break;
        case MENU_RECIPE_ACTIONS:
            recipeActions();
            break;
        case MENU_RECIPE_EDIT:
            recipeEdit();
            break;
        case MENU_RECIPE_RENAME:
            recipeRename();
            break;
        case MENU_RECIPE_DELETE:
            recipeDelete();
            break;
        case MENU_BAKE_SETUP:
            bakeSetup();
            break;
        case MENU_SETTINGS:
            settings();
            break;
        case MENU_CALIB_SUBMENU:
            calibSubmenu();
            break;
        case MENU_OFFSETS:
            offsets();
            break;
        case MENU_CALIB_RESULTS:
            calibResults();
            break;
        case MENU_CALIB_INFO:
            calibInfo();
            break;
    }
}

void OvenUi::mainMenu() {
    _menuCursor = wrap(_menuCursor - _keys.step(), 6);
    if (_keys.select)
        openMainItem();
    _display.renderMainMenu(_menuCursor);
}

void OvenUi::openMainItem() {
    switch (_menuCursor) {
        case 0:
            openList(LIST_RUN);
            break;
        case 1:
            if (_data.recipeCount >= MAX_RECIPES) {
                showMessage("Recipe list full!");
                break;
            }
            _edit = ReflowRecipe();
            makeNewRecipeName(_data.recipes, _data.recipeCount, _edit.name);
            _edit.preheatTemp = 150.0f;
            _edit.soakTemp = 180.0f;
            _edit.peakTemp = 220.0f;
            _edit.rampTimeSec = 90;
            _edit.soakTimeSec = DEFAULT_SOAK_SEC;
            _edit.reflowTimeSec = 45;
            _edit.holdTimeSec = 10;
            AITuner::setDefaultGains(_edit);
            applyNewerCalibration(_edit, _data.calib, _data.calibSeq);
            _editIndex = -1;
            _editField = 0;
            _menu = MENU_RECIPE_EDIT;
            break;
        case 2:
            openList(LIST_EDIT);
            break;
        case 3:
            _bake.temperature = 100;
            _bake.durationMin = std::min<uint16_t>(30, _data.settings.maxBakeMin);
            _bakeField = 0;
            _menu = MENU_BAKE_SETUP;
            break;
        case 4:
            _settingsField = 0;
            _menu = MENU_SETTINGS;
            break;
        case 5:
            _calibCursor = 0;
            _menu = MENU_CALIB_SUBMENU;
            break;
    }
}

void OvenUi::openList(ListPurpose purpose) {
    if (_data.recipeCount == 0) {
        showMessage("No recipes yet");
        return;
    }
    _listPurpose = purpose;
    _recipeCursor = 0;
    _menu = MENU_RECIPE_LIST;
}

void OvenUi::recipeList() {
    _recipeCursor = wrap(_recipeCursor - _keys.step(), _data.recipeCount);
    if (_keys.left) {
        _menu = _listPurpose == LIST_CALIBRATE ? MENU_CALIB_SUBMENU : MENU_MAIN;
    } else if (_keys.select) {
        const ReflowRecipe& recipe = _data.recipes[_recipeCursor];
        if (_listPurpose == LIST_RUN) {
            startRun(CMD_START_REFLOW, recipe, _recipeCursor);
        } else if (_listPurpose == LIST_CALIBRATE) {
            _calibRecipe = recipe;
            startRun(CMD_START_CALIBRATION, recipe, _recipeCursor);
        } else {
            _editIndex = _recipeCursor;
            _actionCursor = 0;
            _menu = MENU_RECIPE_ACTIONS;
        }
    }
    _display.renderRecipeList(_data.recipes, _data.recipeCount, _recipeCursor);
}

void OvenUi::recipeActions() {
    _actionCursor = wrap(_actionCursor - _keys.step(), 3);
    if (_keys.left) {
        _menu = MENU_RECIPE_LIST;
    } else if (_keys.select) {
        _edit = _data.recipes[_editIndex];
        if (_actionCursor == 0) {
            _editField = 0;
            _menu = MENU_RECIPE_EDIT;
        } else if (_actionCursor == 1) {
            padName(_edit.name);
            _namePosition = 0;
            _menu = MENU_RECIPE_RENAME;
        } else {
            _menu = MENU_RECIPE_DELETE;
        }
    }
    _display.renderRecipeActions(_data.recipes[_editIndex].name, _actionCursor);
}

static void stepTemp(float& temp, int step) {
    temp = fmaxf(MIN_SETPOINT_C, fminf(MAX_SETPOINT_C, temp + 5.0f * step));
}

static void stepTime(uint16_t& seconds, int step, int maximum) {
    seconds = (uint16_t)std::max(0, std::min(maximum, seconds + 5 * step));
}

void OvenUi::recipeEdit() {
    const int step = _keys.step();
    switch (_editField) {
        case 0:
            stepTemp(_edit.preheatTemp, step);
            break;
        case 1:
            stepTemp(_edit.soakTemp, step);
            break;
        case 2:
            stepTemp(_edit.peakTemp, step);
            break;
        case 3:
            stepTime(_edit.rampTimeSec, step, MAX_RAMP_SEC);
            break;
        case 4:
            stepTime(_edit.soakTimeSec, step, MAX_SOAK_SEC);
            break;
        case 5:
            stepTime(_edit.reflowTimeSec, step, MAX_REFLOW_SEC);
            break;
        case 6:
            stepTime(_edit.holdTimeSec, step, MAX_HOLD_SEC);
            break;
        case 7:
            if (step != 0)
                _edit.fineTuneEnabled = !_edit.fineTuneEnabled;
            break;
    }
    if (_keys.right)
        _editField = wrap(_editField + 1, RECIPE_FIELDS);
    if (_keys.left) {
        _menu = MENU_MAIN;
    } else if (_keys.select) {
        if (_editIndex < 0 && _data.recipeCount < MAX_RECIPES)
            _editIndex = _data.recipeCount++;
        if (_editIndex >= 0) {
            _data.recipes[_editIndex] = _edit;
            showMessage(saveSettings(_data));
        }
        _menu = MENU_MAIN;
    }
    _display.renderRecipeEdit(_edit, _editField);
}

void OvenUi::recipeRename() {
    char& letter = _edit.name[_namePosition];
    if (_keys.step() != 0)
        letter = stepNameChar(letter, _keys.step());
    if (_keys.right)
        _namePosition = nextNamePosition(_edit.name, _namePosition);
    if (_keys.left) {
        _menu = MENU_RECIPE_ACTIONS;
    } else if (_keys.select) {
        const char* problem =
            renameRecipe(_data.recipes, _data.recipeCount, _editIndex, _edit.name);
        if (problem) {
            showMessage(problem); // the editor stays open
        } else {
            showMessage(saveSettings(_data));
            _menu = MENU_RECIPE_LIST;
        }
    }
    _display.renderRename(_edit.name, _namePosition);
}

void OvenUi::recipeDelete() {
    _display.renderDeleteRecipe(_data.recipes[_editIndex].name);
    if (_keys.left) {
        _menu = MENU_RECIPE_ACTIONS;
    } else if (_keys.select) {
        if (removeRecipe(_data.recipes, _data.recipeCount, _editIndex))
            showMessage(saveSettings(_data));
        _recipeCursor = 0;
        _menu = _data.recipeCount > 0 ? MENU_RECIPE_LIST : MENU_MAIN;
    }
}

void OvenUi::bakeSetup() {
    if (_bakeField == 0) {
        float temp = _bake.temperature;
        stepTemp(temp, _keys.step());
        _bake.temperature = (uint16_t)temp;
    } else {
        const int minutes = _bake.durationMin + _keys.step();
        _bake.durationMin =
            (uint16_t)std::max(1, std::min<int>(minutes, _data.settings.maxBakeMin));
    }
    if (_keys.right)
        _bakeField = 1 - _bakeField;
    if (_keys.left) {
        _menu = MENU_MAIN;
    } else if (_keys.select) {
        // The profile clock waits until the oven is hot, so the whole duration counts
        ReflowRecipe recipe = ReflowRecipe();
        snprintf(recipe.name, sizeof(recipe.name), "Bake");
        recipe.preheatTemp = recipe.soakTemp = recipe.peakTemp = _bake.temperature;
        recipe.reflowTimeSec = (uint16_t)(_bake.durationMin * 60);
        AITuner::setDefaultGains(recipe);
        applyNewerCalibration(recipe, _data.calib, _data.calibSeq);
        startRun(CMD_START_BAKE, recipe, -1);
    }
    _display.renderBakeSetup(_bake, _bakeField);
}

void OvenUi::settings() {
    SystemSettings& s = _data.settings;
    if (_settingsField == 0) {
        if (_keys.up || _keys.down || _keys.select)
            s.useFahrenheit = !s.useFahrenheit;
    } else {
        const int limit = s.maxBakeMin + 5 * _keys.step();
        s.maxBakeMin = (uint16_t)std::max(MIN_BAKE_LIMIT_MIN, std::min(limit, MAX_BAKE_LIMIT_MIN));
    }
    if (_keys.right)
        _settingsField = 1 - _settingsField;
    if (_keys.left) {
        showMessage(saveSettings(_data));
        _menu = MENU_MAIN;
    }
    _display.renderSettings(s, _settingsField);
}

// --- Calibration ---

void OvenUi::calibSubmenu() {
    _calibCursor = wrap(_calibCursor - _keys.step(), 3);
    if (_keys.left) {
        _menu = MENU_MAIN;
    } else if (_keys.select) {
        if (_calibCursor == 0) {
            _offsetField = 0;
            _menu = MENU_OFFSETS;
        } else if (_calibCursor == 1) {
            openList(LIST_CALIBRATE);
        } else {
            _infoRecipe = 0;
            _infoPage = 0;
            _menu = MENU_CALIB_INFO;
        }
    }
    _display.renderCalibSubmenu(_calibCursor);
}

void OvenUi::offsets() {
    // Changes apply at once, so that the reading can be compared with a reference thermometer
    float& offset = _offsetField == 0 ? _data.settings.tc1Offset : _data.settings.tc2Offset;
    const float previous = offset;
    offset =
        fmaxf(-MAX_TC_OFFSET_C, fminf(MAX_TC_OFFSET_C, offset + TC_OFFSET_STEP_C * _keys.step()));
    if (_keys.select)
        offset = 0.0f;
    if (offset != previous)
        _offsetsChanged = true;
    if (_keys.right)
        _offsetField = 1 - _offsetField;
    if (_keys.left) {
        showMessage(saveSettings(_data));
        _menu = MENU_CALIB_SUBMENU;
    }
    _display.renderOffsets(_data.settings, _status.temps, _offsetField);
}

void OvenUi::calibResults() {
    _display.renderCalibTestResults(_calibRecipe.rampTimeSec, _calibRamp,
                                    _calibRecipe.reflowTimeSec, _calibReflow, _calibResult.heatRate,
                                    _calibResult.coolRate, _calibResult.heatDeadTimeMs,
                                    _calibResult.coolDeadTimeMs, _data.recipeCount);
    if (_keys.left) {
        _menu = MENU_CALIB_SUBMENU;
    } else if (_keys.select) {
        _data.calib = _calibResult;
        _data.calibSeq++;
        calibrateRecipes(_data.recipes, _data.recipeCount, _data.calib, _data.calibSeq);
        showMessage(saveSettings(_data));
        showMessage(saveCalibration(_data.calib));
        _menu = MENU_CALIB_SUBMENU;
    }
}

void OvenUi::calibInfo() {
    if (_infoPage != 1 && _data.recipeCount > 0)
        _infoRecipe = wrap(_infoRecipe - _keys.step(), _data.recipeCount);
    if (_keys.select)
        _infoPage = wrap(_infoPage + 1, 3);
    if (_keys.left)
        _menu = MENU_CALIB_SUBMENU;
    _display.renderCalibInfo(_infoRecipe, _data.recipeCount, _data.recipes, _data.calib.heatRate,
                             _data.calib.coolRate, _data.calib.heatDeadTimeMs,
                             _data.calib.coolDeadTimeMs, _infoPage);
}

// --- Oven active or stopped ---

void OvenUi::running() {
    if (_keys.left || _keys.right)
        _showPlot = !_showPlot;

    // Ending a run needs two presses, so that a single accidental one does no harm
    if (_keys.select && !_status.finishing) {
        if (_confirmPasses > 0) {
            OvenCommand command = {};
            command.type = CMD_FINISH;
            if (send(command))
                _confirmPasses = 0;
        } else {
            _confirmPasses = MESSAGE_PASSES;
        }
    }
    if (_confirmPasses > 0)
        _confirmPasses--;

    const char* hint = _status.finishing    ? "Stopped, cooling down"
                       : _confirmPasses > 0 ? "Press S again to stop"
                                            : "S:Stop";
    if (_showPlot) {
        _display.renderLivePlot(_history.data(), _history.count(), _status.telemetry.setpoint,
                                hint);
    } else {
        _display.renderRunning(_status.telemetry, hint);
    }
}

void OvenUi::calibrating() {
    if (_keys.select) {
        OvenCommand command = {};
        command.type = CMD_CANCEL_CALIBRATION;
        if (send(command))
            _menu = MENU_CALIB_SUBMENU;
    }
    const int band = _status.calibBand;
    const CalibData& measured = _status.calibData;
    const float maxRate = _status.calibCooling ? -measured.coolRate[band] : measured.heatRate[band];
    _display.renderCalibTestRunning(_status.calibCooling, band + 1, _status.telemetry.actualTemp,
                                    maxRate, _status.calibRate, _status.telemetry.elapsedSec,
                                    _history.data(), _history.count());
}

void OvenUi::stopped() {
    // Until the control task has reported it, only the button can be the reason
    const StopReason reason = _status.stopReason == STOP_NONE ? STOP_BUTTON : _status.stopReason;
    const char* line1 = "Press SELECT to";
    const char* line2 = "acknowledge.";
    if (!_status.canAcknowledge) {
        const bool stuck = reason == STOP_HEATER_STUCK;
        line1 = stuck ? "Disconnect mains power!" : "Too hot. Wait for";
        line2 = stuck ? "Then let oven cool." : "oven to cool.";
    } else if (_keys.select) {
        OvenCommand command = {};
        command.type = CMD_ACKNOWLEDGE;
        command.stopCount = _oven.stopCount();
        send(command);
    }
    _display.renderEstop(stopReasonText(reason), line1, line2, _status.temps);
}
