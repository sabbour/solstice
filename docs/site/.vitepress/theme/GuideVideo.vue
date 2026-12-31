<script setup lang="ts">
import { withBase } from 'vitepress'

const props = defineProps<{ clip: string; title: string; poster?: string; effect?: boolean; library?: boolean }>()
const release = props.effect ? 'effect-tutorials' : 'sound-design-tour'
const url = `https://github.com/sabbour/solstice/releases/download/${release}/${props.clip}`
const captions = withBase(`/captions/${props.clip}.vtt`)

function pauseWhenClosed(event: Event) {
  const panel = event.currentTarget as HTMLDetailsElement
  if (!panel.open) panel.querySelector('video')?.pause()
}
</script>

<template>
  <component :is="library ? 'details' : 'figure'" :name="library ? 'tutorial' : undefined"
    @toggle="pauseWhenClosed">
    <summary v-if="library">Watch {{ title }}</summary>
    <figcaption v-else>{{ title }}</figcaption>
    <video controls playsinline preload="none" width="100%" :aria-label="title"
      :poster="poster ? withBase(poster) : undefined"
      :src="`${url}.mp4`">
      <track kind="captions" label="English" srclang="en" :src="captions">
    </video>
    <div v-if="library" class="downloads">
      <a :href="`${url}.mp4`" :aria-label="`Download ${title} (MP4)`">Download MP4</a>
      <a :href="effect ? `${url}.vtt` : captions" download :aria-label="`Download ${title} captions (VTT)`">English captions (VTT)</a>
    </div>
  </component>
</template>

<style scoped>
summary {
  color: var(--sol-press);
  cursor: pointer;
  font-weight: 600;
  padding-block: 10px;
}
details video {
  display: block;
  aspect-ratio: 16 / 9;
  background: var(--sol-display);
}
.downloads {
  display: flex;
  flex-wrap: wrap;
  column-gap: 1.5rem;
}
.downloads a {
  padding-block: 10px;
}
</style>
