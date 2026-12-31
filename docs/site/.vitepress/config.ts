import { defineConfig } from 'vitepress'

const repo = 'https://github.com/sabbour/solstice'

export default defineConfig({
  title: 'Solstice',
  description: 'MPE preset editor and Soundpack builder for Windows.',
  base: '/solstice/',
  lang: 'en-US',
  appearance: 'force-dark',
  cleanUrls: true,
  lastUpdated: true,
  head: [
    ['link', { rel: 'icon', type: 'image/svg+xml', href: '/solstice/solstice-app-icon.svg' }],
    ['link', { rel: 'preload', href: '/solstice/fonts/RedHatDisplay-Regular.ttf', as: 'font', type: 'font/ttf', crossorigin: '' }],
    ['meta', { name: 'theme-color', content: '#0e0e10' }],
    ['meta', { property: 'og:title', content: 'Solstice' }],
    ['meta', { property: 'og:description', content: 'MPE preset editor and Soundpack builder for Windows.' }]
  ],
  themeConfig: {
    logo: { src: '/solstice-app-icon.svg', alt: 'Solstice' },
    siteTitle: 'Solstice',
    search: { provider: 'local' },
    nav: [
      { text: 'Home', link: '/' },
      { text: 'User Guide', link: '/guide/', activeMatch: '^/guide/(?!tutorial-library)' },
      { text: 'Tutorials', link: '/guide/tutorial-library' },
      { text: 'Release Notes', link: '/release-notes' },
      { text: 'GitHub', link: repo }
    ],
    sidebar: {
      '/guide/': [
        {
          text: 'Start Here',
          items: [
            { text: 'Overview', link: '/guide/' },
            { text: 'Tutorial library', link: '/guide/tutorial-library' },
            { text: 'Hear your first note', link: '/guide/get-started' },
            { text: 'Build six synth patches', link: '/guide/tutorials' },
            { text: 'Find and save presets', link: '/guide/find-and-save-presets' },
            { text: 'Play and audition', link: '/guide/play-and-audition' },
            { text: 'Troubleshoot', link: '/guide/troubleshoot' }
          ]
        },
        {
          text: 'Shape a Sound',
          collapsed: false,
          items: [
            { text: 'Edit sounds', link: '/guide/edit-sounds' },
            { text: 'Sound design listening lab', link: '/guide/sound-design' },
            { text: 'Sources', link: '/guide/sources' },
            { text: 'Filters', link: '/guide/filters' },
            { text: 'Routing', link: '/guide/routing' },
            { text: 'Effects', link: '/guide/effects' },
            { text: 'Modulation and expression', link: '/guide/modulation' },
            { text: 'Global settings', link: '/guide/global-settings' }
          ]
        },
        {
          text: 'Play and Share',
          items: [
            { text: 'Perform', link: '/guide/perform' },
            { text: 'Match audio with PRISM', link: '/guide/prism' },
            { text: 'Manage Soundpacks', link: '/guide/manage-soundpacks' },
            { text: 'Release Notes', link: '/release-notes' }
          ]
        }
      ]
    },
    socialLinks: [{ icon: 'github', link: repo }],
    editLink: {
      pattern: `${repo}/edit/main/docs/site/:path`,
      text: 'Edit this page on GitHub'
    },
    footer: {
      message: `Solstice is MIT licensed. <a href="${repo}/blob/main/CONTRIBUTING.md">Contribute</a> | <a href="/solstice/dev-infrastructure">Dev Infrastructure</a>`,
      copyright: 'ROLI, Equator2, and ROLI Studio Player are trademarks of their owners.'
    }
  }
})
