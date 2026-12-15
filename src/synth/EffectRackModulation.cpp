// Compile these controls with the private slot states. The public header keeps those types opaque.
#include "EffectRack.cpp"

namespace solstice::synth
{
void EffectRack::setChorus (std::size_t slot, float speed, float mix) noexcept
{
    if (slot >= state->slots.size())
        return;
    if (auto& chorus = state->slots[slot].chorus)
    {
        const auto rate = chorus->centerFrames / 0.015;
        const auto hz = 0.1 + 9.9 * std::pow (unit (speed, 0.3), 2);
        chorus->advance = std::fmod (ChorusState::twoPi * hz / rate, ChorusState::twoPi);
        chorus->gains = ChorusState::mixGains (unit (mix, 0.25));
    }
}

void EffectRack::setBigReverbMix (std::size_t slot, float mix) noexcept
{
    if (slot < state->slots.size())
        if (auto& reverb = state->slots[slot].bigReverb)
            reverb->dryWet = unit (mix, 0.4);
}
} // namespace solstice::synth
