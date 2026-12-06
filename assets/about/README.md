# About banner

`solstice-about-banner.svg` is the banner at the top of the About Solstice window. The banner is 720 by 190 units and scales to any size.

The art shows a low sun on a long horizon. Light bands and sun paths rise around the sun. The highest path stops above the horizon and carries the solstice dot, as in the Solstice mark. The art uses only the colors in [DESIGN.md](../../DESIGN.md): window, display, and panel for the sky, Glide `#ff9a1f` for the sun and the light, and primary ink `#f2f2ef` for the horizon, the paths, and the letters.

The art is original vector work for Solstice. No image model, photo, or third-party art went into it. The `SOLSTICE` letters are the outline path from [`assets/solstice-wordmark.svg`](../solstice-wordmark.svg), copied without change and placed with one translate and one scale. The file needs no installed font.

The banner uses paths, rectangles, circles, linear and radial gradients, opacity, and one clip path. JUCE `Drawable` can render each of these. If you change the wordmark, copy the new letters path into the banner.

The banner is part of Solstice and uses the MIT License in [LICENSE](../../LICENSE).
