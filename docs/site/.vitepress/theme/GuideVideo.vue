<script setup lang="ts">
import { withBase } from 'vitepress'

defineProps<{ clip: string; title: string; poster?: string }>()
</script>

<template>
  <figure>
    <figcaption>{{ title }}</figcaption>
    <video controls playsinline preload="none" width="100%" :aria-label="title"
      :poster="poster ? withBase(poster) : undefined"
      :src="`https://github.com/sabbour/solstice/releases/download/sound-design-tour/${clip}.mp4`">
      <track kind="captions" label="English" srclang="en" :src="withBase(`/captions/${clip}.vtt`)">
    </video>
  </figure>
</template>
