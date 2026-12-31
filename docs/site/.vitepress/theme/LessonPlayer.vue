<script setup lang="ts">
import { computed, onBeforeUnmount, ref } from 'vue'
import { withBase } from 'vitepress'
import peaks from './auditionPeaks.json'

const props = defineProps<{ clip: string; before: string; after: string }>()
const tracks = ref<HTMLAudioElement[]>([])
const selected = ref(0)
const playing = ref(false)
const time = ref(0)
const error = ref(false)
const keys = computed(() => [`${props.clip}-a`, `${props.clip}-b`])
const waveform = computed(() => peaks[keys.value[selected.value] as keyof typeof peaks])

function pause() {
  tracks.value.forEach(track => track.pause())
  playing.value = false
}

async function play() {
  const track = tracks.value[selected.value]
  document.querySelectorAll<HTMLAudioElement>('audio[data-lesson]').forEach(other => {
    if (other !== track) other.pause()
  })
  error.value = false
  try {
    await track.play()
  } catch (reason) {
    if (!(reason instanceof DOMException && reason.name === 'AbortError')) error.value = true
  }
}

function select(index: number) {
  if (index === selected.value) return
  const current = tracks.value[selected.value]
  const resume = !current.paused
  time.value = current.ended ? 0 : current.currentTime
  pause()
  selected.value = index
  error.value = false
  tracks.value[index].currentTime = time.value
  if (resume) play()
}

function seek(event: Event) {
  time.value = (event.target as HTMLInputElement).valueAsNumber
  tracks.value[selected.value].currentTime = time.value
}

onBeforeUnmount(pause)
</script>

<template>
  <div class="audition" role="group" :aria-label="`Compare ${before} and ${after}`">
    <audio v-for="(key, i) in keys" :key="key" ref="tracks" data-lesson preload="none"
      :src="withBase(`/audio/${key}.mp3`)"
      @play="playing = true" @pause="i === selected && (playing = false)"
      @timeupdate="i === selected && (time = tracks[i].currentTime)" />
    <button class="play" :aria-label="playing ? 'Pause audio' : 'Play audio'" @click="playing ? pause() : play()">
      <svg viewBox="0 0 16 16" width="18" height="18" fill="currentColor" aria-hidden="true">
        <path v-if="playing" d="M3 2h4v12H3zM9 2h4v12H9z" />
        <path v-else d="M4 1v14l11-7z" />
      </svg>
    </button>
    <div class="versions">
      <button v-for="(label, i) in [before, after]" :key="label" :aria-pressed="selected === i" @click="select(i)">
        {{ label }}
      </button>
    </div>
    <div class="wave">
      <svg viewBox="0 0 360 100" preserveAspectRatio="none" aria-hidden="true">
        <rect v-for="(height, i) in waveform" :key="i" :x="i * 3" :y="49 - height / 2"
          width="2" :height="height + 2" :fill="i < time * 24 ? 'var(--sol-glide)' : 'var(--sol-caption)'" />
      </svg>
      <input type="range" aria-label="Audio position" min="0" max="5" step="0.05" :value="time"
        :aria-valuetext="`${time.toFixed(1)} seconds`" @input="seek">
    </div>
    <span>0:0{{ Math.min(5, Math.floor(time)) }} / 0:05</span>
    <span v-if="error" role="alert">The sample did not play. Select Play to try again.</span>
  </div>
</template>

<style scoped>
.audition, .versions, .play { display: flex; align-items: center; }
.audition {
  flex-wrap: wrap;
  gap: var(--sol-gutter);
  padding: var(--sol-gutter);
  margin: 1rem 0;
  background: var(--sol-display);
  border: 1px solid var(--sol-hairline);
  border-radius: var(--sol-radius-tile);
  font-size: .875rem;
  color: var(--sol-ink-2);
  font-variant-numeric: tabular-nums;
}
.play { justify-content: center; width: 42px; height: 42px; border-radius: 50%; background: var(--sol-glide); color: var(--sol-display); }
.versions { flex-wrap: wrap; gap: 2px; }
.versions button { background: var(--sol-panel); padding: .45rem .7rem; border-radius: var(--sol-radius-control); }
.versions button[aria-pressed=true] { background: var(--sol-active); color: var(--sol-ink); box-shadow: inset 0 -2px var(--sol-glide); }
button:hover { filter: brightness(1.15); }
.wave { position: relative; flex: 1 1 135px; height: 44px; }
.wave svg, .wave input { position: absolute; inset: 0; width: 100%; height: 100%; }
.wave input { opacity: 0; cursor: pointer; }
.wave:focus-within, button:focus-visible { outline: 2px solid var(--sol-press); outline-offset: 3px; }
@media (max-width: 540px) {
  .versions { flex: 1; }
  .wave { flex-basis: 60%; }
}
</style>
