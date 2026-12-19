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

void EffectRack::setChorus (
    const std::size_t slot, const float speed, const float mix,
    const float depth, const float stereoWidth) noexcept
{
    setChorus (slot, speed, mix);
    if (slot < state->slots.size())
        if (auto& chorus = state->slots[slot].chorus)
        {
            const auto rate = chorus->centerFrames / 0.015;
            chorus->excursion = rate * (0.001 + 0.004 * unit (depth, 0.3));
            chorus->phaseOffset = 0.25 * ChorusState::twoPi * unit (stereoWidth, 0.5);
        }
}

void EffectRack::setRoutingFeedback (const float feedback) noexcept
{
    if (! state->bypass && state->usesFeedback())
        state->feedback = unit (feedback, 0.0);
}

void EffectRack::setBigReverbMix (std::size_t slot, float mix) noexcept
{
    if (slot < state->slots.size())
        if (auto& reverb = state->slots[slot].bigReverb)
            reverb->dryWet = unit (mix, 0.4);
}

void EffectRack::setBigReverbDampingGain (
    const std::size_t slot, const float dampingGain) noexcept
{
    if (slot < state->slots.size())
        if (auto& reverb = state->slots[slot].bigReverb)
            reverb->setDampingGain (dampingGain);
}

void EffectRack::setBigReverbDecay (std::size_t slot, float decay) noexcept
{
    if (slot < state->slots.size())
        if (auto& reverb = state->slots[slot].bigReverb)
            reverb->decay = unit (decay, 0.7);
}

void EffectRack::setBigReverbDensity (
    std::size_t slot, float density) noexcept
{
    if (slot < state->slots.size())
        if (auto& reverb = state->slots[slot].bigReverb)
            reverb->setDensity (density);
}

void EffectRack::setCompressor (
    const std::size_t slot, const std::array<float, 7>& values) noexcept
{
    if (slot < state->slots.size())
        if (auto& compressor = state->slots[slot].compressor)
            compressor->set (values);
}

void EffectRack::setGrainDelay (
    const std::size_t slot, const std::array<float, 11>& values) noexcept
{
    if (slot >= state->slots.size())
        return;
    if (auto& delay = state->slots[slot].grainDelay)
    {
        delay->settings.time = unit (values[0], 0.1157894730567932);
        delay->settings.rate = unit (values[1], 0.2);
        delay->settings.density = unit (values[2], 0.6);
        delay->settings.tilt = unit (values[3], 0.5);
        delay->settings.spread = unit (values[4], 0.5);
        delay->settings.detune = unit (values[5], 0.0);
        delay->settings.pitch = unit (values[6], 1.0);
        delay->settings.width = unit (values[7], 0.4);
        delay->settings.dry = unit (values[8], 1.0);
        delay->settings.wet = unit (values[9], 0.4);
        delay->settings.feedback = unit (values[10], 0.15);
        delay->dry = mixerGain (
            static_cast<float> (delay->settings.dry));
        delay->wet = mixerGain (
            static_cast<float> (delay->settings.wet));
        delay->feedback = static_cast<float> (
            delay->settings.feedback);
        delay->tilt = static_cast<float> (delay->settings.tilt);
        delay->width = static_cast<float> (delay->settings.width);
        delay->detune = 1.0F + static_cast<float> (
            delay->settings.detune);
        const auto semitones = 24.0F * static_cast<float> (
            delay->settings.pitch) - 12.0F;
        const auto x = (semitones / 12.0F) * std::log (2.0F);
        delay->pitch = (128.0F + x) / (128.0F - x);
        for (int index = 0; index < 6; ++index)
            delay->pitch *= delay->pitch;
        delay->pitch *= 440.0F;
        delay->tempo = 0.0;
    }
}

void EffectRack::setUtilityGain (
    const std::size_t slot, const float gain) noexcept
{
    if (slot >= state->slots.size())
        return;
    auto& utility = state->slots[slot].utility;
    if (state->slots[slot].type == EffectType::UtilityGain
        && state->slots[slot].enabled)
    {
        const auto decibels = -100.0 + 136.0 * std::pow (
            unit (gain, 0.5), 1.0 / 2.254249334335327);
        utility.gain.select (
            static_cast<float> (std::pow (10.0, decibels / 20.0)));
    }
}

void EffectRack::setBitcrusher (
    const std::size_t slot, const std::array<float, 6>& values) noexcept
{
    if (slot >= state->slots.size())
        return;
    if (auto& effect = state->slots[slot].bitcrusher)
        effect->set (values);
}

void EffectRack::setSimpleDistortion (
    const std::size_t slot, const std::array<float, 7>& values) noexcept
{
    if (slot < state->slots.size())
        if (auto& effect = state->slots[slot].simpleDistortion)
            effect->set (values);
}

void EffectRack::setModelDelay (
    const std::size_t slot, const std::array<float, 10>& values) noexcept
{
    if (slot >= state->slots.size())
        return;
    if (auto& effect = state->slots[slot].delay)
        if (effect->kind == EffectType::ModelDelay)
            effect->setModel (values);
}

void EffectRack::setEqualizerGain (
    const std::size_t slot, const std::size_t band,
    const float gain) noexcept
{
    if (slot < state->slots.size())
        if (auto& effect = state->slots[slot].equalizer)
            effect->setGain (band, gain);
}

void EffectRack::setPhaserMix (
    const std::size_t slot, const float mix) noexcept
{
    if (slot < state->slots.size())
        if (auto& effect = state->slots[slot].phaser)
            effect->setMix (mix);
}

void EffectRack::setFlangerMix (
    const std::size_t slot, const float mix) noexcept
{
    if (slot < state->slots.size())
        if (auto& effect = state->slots[slot].flanger)
            effect->setMix (mix);
}

void EffectRack::setSimpleDelay (
    const std::size_t slot, const std::array<float, 6>& values) noexcept
{
    if (slot >= state->slots.size())
        return;
    if (auto& effect = state->slots[slot].delay)
        if (effect->kind == EffectType::SimpleDelay)
        {
            effect->timing.length[0] = unit (values[0], 0.25);
            effect->timing.length[1] = unit (values[3], 0.25);
            effect->tempo = 0.0;
            effect->feedback[0] = unit (values[1], 0.1);
            effect->wet[0] = unit (values[2], 0.6);
            effect->feedback[1] = unit (values[4], 0.1);
            effect->wet[1] = unit (values[5], 0.6);
        }
}
} // namespace solstice::synth
