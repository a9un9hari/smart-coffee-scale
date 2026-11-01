#ifndef STATE_MACHINE_H
#define STATE_MACHINE_H

#include <Arduino.h>
#include "config.h"
#include "data_types.h"
#include "motor.h"
#include "weight_flow.h"

enum StateMachineEvent {
    EVT_CUP_DETECTED,      // GRINDER mode: weight settled matching the active cup profile
    EVT_BLE_START,          // app "Start" - grinder: manual start w/o cup match; espresso: start pull
    EVT_BLE_STOP,            // app "Stop" - abort current grind/pull back to idle
    EVT_WEIGHT_CHANGED,       // espresso: weight moved off zero, pull started
    EVT_TARGET_REACHED,       // grinder: dose complete
    EVT_SHOT_STABLE,          // espresso: weight held steady, shot done
    EVT_ERROR_OCCURRED,
    EVT_EMERGENCY_STOP        // app e-stop command - abort to IDLE from anywhere
};

class StateMachine {
public:
    void init(SystemStatus *status);
    void attachMotor(MotorControl *motor) { _motor = motor; }
    void update();                        // call every STATE_MACHINE_UPDATE_MS
    void onEvent(StateMachineEvent event);
    void onModeCommand(SystemMode requested_mode); // app mode toggle, only honored from an idle-ish state
    SystemState getCurrentState() const { return _status->state; }

    // Weight at the moment the current/last grind session started - lets
    // GrinderController compute how much was actually delivered once a
    // grind finishes (current_weight_g - this), to feed the overshoot
    // learning EMA. Meaningless outside/before a grind session.
    float getSessionStartWeightG() const { return _session_start_weight_g; }

    // How many grams early GRINDING should stop, to compensate for
    // grounds that keep falling after the motor is commanded off -
    // GrinderController updates this every cycle from the active cup
    // profile's learned overshoot (OvershootData) before calling update().
    // 0 = stop exactly at target_weight_g (today's behavior, and the
    // default until a profile has learned a correction).
    void setStopOffsetG(float offset_g) { _stop_offset_g = offset_g; }

    // Top-up pulse: re-enters GRINDING from IDLE for duration_ms, keeping
    // the current session's start weight (it continues the same dose, not
    // a new one). Ends at the deadline, or early if the dose reaches the
    // full target - the learned stop offset is NOT applied here, since a
    // settled undershoot is usually already above target-minus-offset and
    // would stop the pulse on its first check. Only honored in GRINDER
    // mode from IDLE; returns false otherwise.
    bool startTopUpPulse(uint32_t duration_ms);
    bool isTopUpPulseActive() const { return _pulse_active; }
    // Whether the most recent GRINDING run that ended was a top-up pulse.
    bool lastGrindWasTopUpPulse() const { return _pulse_active_last; }

private:
    SystemStatus *_status;
    MotorControl *_motor = nullptr;

    // Weight at the moment a grind session started (cup auto-detect or
    // manual BLE start) - GRINDING completion is measured relative to
    // this, not raw current_weight_g, so it doesn't matter how much the
    // dosing cup itself weighs.
    float _session_start_weight_g = 0.0f;

    float _stop_offset_g = 0.0f;

    // Delivered-weight flow for the predictive stop (GRIND_STOP_PREDICT_S),
    // fed once per HX711_READ_INTERVAL_MS while a main grind runs.
    WeightFlow _flow;
    uint32_t _flow_last_ms = 0;

    bool _pulse_active = false;
    bool _pulse_active_last = false;
    uint32_t _pulse_end_ms = 0;

    // PULLING-state tracking: weight considered "stable" once it hasn't
    // moved for ESPRESSO_STABLE_MS - that's when a shot is done.
    float _pulling_last_weight_g;
    uint32_t _pulling_stable_since_ms;
    bool _pulling_tracking;

    void transitionTo(SystemState new_state);
    void handleGrinderEvent(StateMachineEvent event);
    void handleEspressoEvent(StateMachineEvent event);
};

#endif // STATE_MACHINE_H
