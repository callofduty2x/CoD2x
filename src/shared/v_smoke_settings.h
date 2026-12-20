#pragma once

// Server-owned numeric settings. X(name, default, minimum, maximum)
#define COD2_SMOKE_POLICY_FIELDS(X) \
    X(style, 0.f, 0.f, 1.f) \
    X(density, .07f, .001f, 1.f) \
    X(width, 1.8f, .5f, 2.25f) \
    X(height, 1.5f, .5f, 2.f) \
    X(bloom_rate, 512.f, 64.f, 32768.f) \
    X(bloom_time, 0.f, 0.f, 30.f) \
    X(thicken, .5f, .05f, 3.f) \
    X(duration, 48.f, 10.f, 90.f) \
    X(fade_time, 12.f, 1.f, 30.f) \
    X(fx_after_smoke, 0.f, 0.f, 2.f) \
    X(brightness, .55f, .1f, 2.f) \
    X(variation, .59f, 0.f, 3.f) \
    X(shadow_strength, .35f, 0.f, 1.f) \
    X(lightgrid_strength, .65f, 0.f, 1.f) \
    X(edge_softness, .40f, .05f, .8f) \
    X(height_gradient, .32f, 0.f, 1.f) \
    X(billow_size, 400.f, 20.f, 1000.f) \
    X(billow_strength, 1.95f, 0.f, 3.f) \
    X(billow_speed, 1.f, .1f, 4.f) \
    X(wisp_size, 105.f, 10.f, 500.f) \
    X(wisp_strength, 1.52f, 0.f, 3.f) \
    X(wisp_speed, 1.f, .1f, 4.f) \
    X(rise_speed, 1.f, .1f, 4.f) \
    X(tint_r, 1.05f, 0.f, 2.f) \
    X(tint_g, 1.01f, 0.f, 2.f) \
    X(tint_b, .94f, 0.f, 2.f) \
    X(tint_amount, .16f, 0.f, 1.f)
