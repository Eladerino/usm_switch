/* Right-stick response, pure so the host tests exercise the shipped math.
   Order matters: deadzone first, then sensitivity. Multiplying the raw axis
   first (the old path) shrank the effective deadzone above 1.0x -- drift and
   a jump off centre -- and grew it below 1.0x, so 0.5x also threw away the
   inner ~7000 counts. Now +/-STICK_DEADZONE counts are centred at every
   setting and the remaining travel is normalized to 0..1 per sign (the
   positive rail is 32767, the negative -32768, so one denominator would
   leave a rail unreachable).

   Sensitivity is a deflection multiplier, not a speed multiplier: the guest
   owns the camera's angular rate, so above 1.0x this reaches full deflection
   sooner and cannot turn the camera faster than the game's maximum. Below
   1.0x it does lower the maximum deflection handed over. Linear on purpose:
   the guest's own response curve is unknown, and stacking an invented host
   curve on it would be a feel change with no evidence behind it. */
#pragma once

#define STICK_DEADZONE 3500

/* v: libnx axis counts. -32768..32767 as read, but an inverted axis can hand
   in +32768 (-(-32768)); that is full positive, not an error. */
static inline double stick_deadzoned(int v) {
    if (v > 32768) v = 32768;
    if (v < -32768) v = -32768;
    if (v >= -STICK_DEADZONE && v <= STICK_DEADZONE) return 0.0;
    if (v > 0) {
        double n = (double)(v - STICK_DEADZONE) / (32767.0 - STICK_DEADZONE);
        return n > 1.0 ? 1.0 : n;
    }
    double n = (double)(v + STICK_DEADZONE) / (32768.0 - STICK_DEADZONE);
    return n < -1.0 ? -1.0 : n;
}

/* Normalized deflection -1..1 after sensitivity, clamped to the rails.
   A non-positive or NaN sensitivity reads as 1.0 rather than deadening or
   flipping the stick; options_get_sensitivity only returns its table, so
   this is a guard, not a behaviour anyone can select. */
static inline double stick_response(int v, float sens) {
    if (!(sens > 0.0f)) sens = 1.0f;
    double n = stick_deadzoned(v) * (double)sens;
    return n > 1.0 ? 1.0 : n < -1.0 ? -1.0 : n;
}

/* Normalized -1..1 into the range the guest set with DIPROP_RANGE. Centre of
   0..65535 stays 32768, as the old axis() had it; both rails are exact
   (the old rescale stopped a count short of each). */
static inline int stick_axis_value(double n, int lo, int hi) {
    if (!(n >= -1.0)) n = n < 0.0 ? -1.0 : 0.0;  /* NaN centres */
    if (n > 1.0) n = 1.0;
    double t = (n + 1.0) * 0.5;
    double span = (double)hi - (double)lo;
    return lo + (int)(span * t + (span >= 0.0 ? 0.5 : -0.5));
}
