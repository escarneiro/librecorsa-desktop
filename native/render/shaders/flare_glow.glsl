/// How strong a lamp's glare is this far from its middle, 1 at its rim: the web's getFlareTexture
float flareGlow(float out_) {
    if (out_ < 0.28)
        return mix(1.0, 0.75, out_ / 0.28);
    if (out_ < 0.6)
        return mix(0.75, 0.18, (out_ - 0.28) / 0.32);
    return mix(0.18, 0.0, min((out_ - 0.6) / 0.4, 1.0));
}
