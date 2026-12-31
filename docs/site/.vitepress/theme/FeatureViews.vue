<script setup lang="ts">
import { computed, ref } from 'vue'
import { withBase } from 'vitepress'

const props = defineProps<{
  title: string
  views: { name: string; text: string; image: string; alt: string }[]
}>()
const selected = ref(0)
const current = computed(() => props.views[selected.value])
const image = computed(() => withBase(`/images/${current.value.image}`))
</script>

<template>
  <section class="feature-views">
    <h2>{{ title }}</h2>
    <div role="group" :aria-label="`${title} screenshots`">
      <button v-for="(view, index) in views" :key="view.name" type="button"
        :aria-pressed="selected === index" @click="selected = index">
        <strong>{{ view.name }}</strong>
        {{ view.text }}
      </button>
    </div>
    <a class="capture" :href="image" :aria-label="`View ${current.name} full size`">
      <img :src="image" :alt="current.alt" width="1461" height="972" loading="lazy">
    </a>
  </section>
</template>

<style scoped>
.feature-views {
  grid-template-columns: minmax(0, 2fr) minmax(0, 3fr);
  column-gap: 3.5%;
}
h2 { grid-column: 1 / -1; }
button {
  display: block;
  width: 100%;
  text-align: left;
  padding: 16px 20px;
  border-left: 3px solid var(--sol-hairline);
  font-size: 1rem;
  line-height: 1.45;
}
strong {
  display: block;
  font-size: 1.25rem;
  color: var(--sol-ink);
  margin-bottom: 4px;
}
button:hover { background: var(--sol-panel); }
button:focus-visible { outline: 2px solid var(--sol-press); outline-offset: 2px; }
button[aria-pressed=true] {
  background: var(--sol-display);
  border-color: var(--sol-glide);
}
button[aria-pressed=true] strong { color: var(--sol-glide); }
@media (max-width: 900px) {
  .feature-views { grid-template-columns: minmax(0, 1fr); }
  button { padding: 12px 16px; }
}
</style>
