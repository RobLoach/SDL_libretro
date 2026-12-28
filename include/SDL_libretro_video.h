/**
 * SDL_libretro - Video System
 *
 * @file SDL_libretro_video.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_VIDEO_IMPL_ONCE)
#define SDL_LIBRETRO_VIDEO_IMPL_ONCE

/**
 * @internal
 * Maps a libretro pixel format over to an SDL_PixelFormat.
 */
static SDL_PixelFormat SDL_Libretro_GetTextureFormat(enum retro_pixel_format fmt) {
    switch (fmt) {
        case RETRO_PIXEL_FORMAT_XRGB8888: return SDL_PIXELFORMAT_XRGB8888;
        case RETRO_PIXEL_FORMAT_RGB565: return SDL_PIXELFORMAT_RGB565;
        case RETRO_PIXEL_FORMAT_0RGB1555: return SDL_PIXELFORMAT_XRGB1555;
        default: return SDL_PIXELFORMAT_RGB565;
    }
}

/**
 * @internal
 * Releases any in-flight software-framebuffer texture lock.
 *
 * Safe to call when no lock is held. Called before re-locking and before the texture is destroyed/recreated, so a core that acquires a buffer can't leave the texture locked or `softwareFramebufferPixels` dangling.
 */
static void SDL_Libretro_ReleaseSoftwareFramebuffer(SDL_Libretro* lr) {
    if (!lr->core.softwareFramebufferPixels) {
        return;
    }
    if (lr->core.texture) {
        SDL_UnlockTexture(lr->core.texture);
    }
    lr->core.softwareFramebufferPixels = NULL;
}

/**
 * @internal
 * Forgets the texture once SDL frees it.
 *
 * Destroying a renderer or its window frees the textures made with it, and a new renderer often gets the old one's address, so comparing pointers can't tell.
 */
static void SDLCALL SDL_Libretro_OnTextureDestroyed(void* userdata, void* value) {
    (void)value;
    ((SDL_Libretro*)userdata)->core.texture = NULL;
}

/**
 * @internal
 * Initialize the libretro video system.
 */
static bool SDL_Libretro_InitVideo(SDL_Libretro* lr) {
    if (!lr || !lr->renderer) return false;

    // Make sure we're starting a clean video context.
    SDL_Libretro_CloseVideo(lr);

    // If there is no desired width/height, select an arbitrary one.
    if (lr->core.width == 0 || lr->core.height == 0) {
        lr->core.width = 320;
        lr->core.height = 240;
    }

    // Build the Texture.
    lr->core.texture = SDL_CreateTexture(lr->renderer, SDL_Libretro_GetTextureFormat(lr->core.pixelFormat), SDL_TEXTUREACCESS_STREAMING, lr->core.width, lr->core.height);

    if (!lr->core.texture) {
        SDL_SetError("[SDL_Libretro] Failed to create texture: %s", SDL_GetError());
        return false;
    }
    lr->core.videoReinitPending = false;
    SDL_SetPointerPropertyWithCleanup(SDL_GetTextureProperties(lr->core.texture), "SDL_libretro.context", lr, SDL_Libretro_OnTextureDestroyed, lr);

    SDL_SetTextureScaleMode(lr->core.texture, lr->scaleMode);
    return true;
}

/**
 * @internal
 * Cleans up any video memory reserved for the core.
 */
static void SDL_Libretro_CloseVideo(SDL_Libretro* lr) {
    if (!lr) return;

    SDL_Libretro_ReleaseSoftwareFramebuffer(lr);
    SDL_Texture* texture = lr->core.texture;
    if (texture) {
        // Runs the cleanup now, as the texture outlives the context if the application holds a reference to it.
        SDL_ClearProperty(SDL_GetTextureProperties(texture), "SDL_libretro.context");
        SDL_DestroyTexture(texture);
        lr->core.texture = NULL;
    }
}

static void SDL_Libretro_VideoRefresh(const void* data, unsigned width, unsigned height, size_t pitch) {
    SDL_Libretro* lr = SDL_Libretro_active;
    if (!lr) return;

    // Software framebuffer (RETRO_ENVIRONMENT_GET_CURRENT_SOFTWARE_FRAMEBUFFER)
    if (lr->core.softwareFramebufferPixels) {
        void* swfb = lr->core.softwareFramebufferPixels;
        SDL_Libretro_ReleaseSoftwareFramebuffer(lr);
        if (data == swfb) return;
    }

    if (!data) return;

    // A hardware-rendered core signals its frame via this sentinel rather than a real pointer; we're software-only, so there's nothing to copy.
    if (data == RETRO_HW_FRAME_BUFFER_VALID) return;

    // An empty frame has nothing to copy, and must not be taken as a new frame size.
    if (width == 0 || height == 0) return;

    // Rebuild the texture when the core's frame dimensions change.
    if (width != lr->core.width || height != lr->core.height) {
        lr->core.width = width;
        lr->core.height = height;

        // Skip the event when SET_GEOMETRY already announced this size.
        if (width != lr->core.reportedWidth || height != lr->core.reportedHeight) {
            lr->core.reportedWidth = width;
            lr->core.reportedHeight = height;
            SDL_Libretro_PushEvent(lr, SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, NULL);
        }
        if (!SDL_Libretro_InitVideo(lr)) return;
    }
    else if (lr->core.videoReinitPending) {
        // The pixel format changed, so this frame doesn't match the old texture.
        if (!SDL_Libretro_InitVideo(lr)) return;
    }

    // Make sure the texture is workable.
    if (!lr->core.texture) return;

    // Copy straight into the texture's backing memory to avoid the extra staging copy SDL_UpdateTexture() makes.
    void* pixels = NULL;
    int lockPitch = 0;
    if (!SDL_LockTexture(lr->core.texture, NULL, &pixels, &lockPitch)) {
        return;
    }

    // Only the visible pixels of a row are copied, as either pitch may carry padding the other side doesn't have.
    const Uint8* src = (const Uint8*)data;
    Uint8* dst = (Uint8*)pixels;
    size_t rowBytes = (size_t)width * SDL_BYTESPERPIXEL(SDL_Libretro_GetTextureFormat(lr->core.pixelFormat));
    rowBytes = SDL_min(rowBytes, SDL_min(pitch, (size_t)lockPitch));
    if (pitch == (size_t)lockPitch && rowBytes == pitch) {
        // The strides match, so we can do a straight copy.
        SDL_memcpy(dst, src, rowBytes * height);
    }
    else {
        for (size_t y = 0; y < height; y++) {
            SDL_memcpy(dst + y * lockPitch, src + y * pitch, rowBytes);
        }
    }

    SDL_UnlockTexture(lr->core.texture);
}

/**
 * Set the renderer the libretro context draws into.
 *
 * If a game is already loaded, setting the renderer builds the video texture immediately.
 * Call this again after destroying and recreating the renderer; the picture
 * returns with the core's next frame.
 *
 * @param lr the libretro context.
 * @param renderer the renderer to draw into; must not be NULL.
 * @returns true on success, false on invalid arguments or if the texture (re)build fails.
 */
bool SDL_Libretro_SetRenderer(SDL_Libretro* lr, SDL_Renderer* renderer) {
    if (!lr || !renderer) {
        SDL_SetError("[SDL_Libretro] Invalid context");
        return false;
    }

    bool changed = (lr->renderer != renderer);
    lr->renderer = renderer;
    lr->window = SDL_GetRenderWindow(renderer);

    // Build the texture if a game is loaded but has none yet (deferred init after
    // a renderer-less LoadGame), or rebuild it against the new renderer on a swap
    // (a texture is bound to the renderer that created it). With no game loaded,
    // LoadGame's InitVideo handles it once the geometry is known.
    if (lr->core.gameLoaded && (!lr->core.texture || changed)) {
        return SDL_Libretro_InitVideo(lr);
    }

    return true;
}

/**
 * Get the renderer the context draws into.
 *
 * @param lr the libretro context.
 * @returns the renderer set via SDL_Libretro_SetRenderer(), or NULL if none.
 */
SDL_Renderer* SDL_Libretro_GetRenderer(const SDL_Libretro* lr) {
    return lr ? lr->renderer : NULL;
}

/**
 * Get the streaming texture that holds the core's most recent video frame.
 *
 * The texture is owned by the libretro context; do not destroy it. It is
 * recreated when the core's frame size changes, the renderer changes or its
 * device is reset, or a new game is loaded, so fetch it again rather than
 * caching the pointer.
 *
 * @param lr the libretro context.
 * @returns the frame texture, or NULL if no video has been initialized yet.
 *
 * @see SDL_Libretro_Render()
 * @see SDL_Libretro_CreateSurface()
 */
SDL_Texture* SDL_Libretro_GetTexture(const SDL_Libretro* lr) {
    return (lr && lr->core.texture) ? lr->core.texture : NULL;
}

/**
 * Creates a new surface from the current libretro context.
 *
 * The frame is copied at its native size, unscaled and unrotated. The Surface
 * must be destroyed after use with SDL_DestroySurface().
 *
 * @param lr the libretro context.
 * @returns a new surface holding the current frame, or NULL if there is no
 *          frame or renderer yet, or if reading the pixels back failed.
 *
 * @see SDL_Libretro_SaveScreenshot()
 */
SDL_Surface* SDL_Libretro_CreateSurface(const SDL_Libretro* lr) {
    if (!lr || !lr->core.texture || !lr->renderer) return NULL;

    // Blit the current frame 1:1 into an offscreen target texture
    // and read it back.
    SDL_Renderer* renderer = lr->renderer;
    int w = (int)lr->core.width;
    int h = (int)lr->core.height;

    SDL_Texture* target = SDL_CreateTexture(renderer, SDL_Libretro_GetTextureFormat(lr->core.pixelFormat), SDL_TEXTUREACCESS_TARGET, w, h);
    if (!target) return NULL;

    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    SDL_Surface* out = NULL;
    if (SDL_SetRenderTarget(renderer, target)) {
        // Draw the frame unscaled and unrotated into the target, then read it.
        if (SDL_RenderTexture(renderer, lr->core.texture, NULL, NULL)) {
            out = SDL_RenderReadPixels(renderer, NULL);
        }
        SDL_SetRenderTarget(renderer, prevTarget);
    }

    SDL_DestroyTexture(target);
    return out;
}

/**
 * Saves a PNG screenshot of the current frame.
 *
 * The frame is saved at its native size, turned upright by the core's rotation
 * like SDL_Libretro_Render() shows it.
 *
 * @param lr the libretro context.
 * @param path the destination file, or NULL for "screenshot.png".
 * @returns true when the file was written, false on failure.
 *
 * @see SDL_Libretro_CreateSurface()
 */
bool SDL_Libretro_SaveScreenshot(const SDL_Libretro* lr, const char* path) {
    SDL_Surface* screenshot = SDL_Libretro_CreateSurface(lr);
    if (screenshot == NULL) {
        return false;
    }

    if (lr->core.rotation != 0) {
        // Clockwise, so negate the angle like SDL_Libretro_Render() does.
        SDL_Surface* rotated = SDL_RotateSurface(screenshot, -(lr->core.rotation * 90.0f));
        SDL_DestroySurface(screenshot);
        if (rotated == NULL) {
            return false;
        }
        screenshot = rotated;
    }

    bool saved = SDL_SavePNG(screenshot, path != NULL ? path : "screenshot.png");
    SDL_DestroySurface(screenshot);
    return saved;
}

/**
 * @internal
 * Shrink `*rect` from the available area to the on-screen rectangle.
 *
 * Letterboxed to the aspect ratio, inverted for a 90/270 turn when
 * `rotated`. In the integer-scale mode, the core's height is scaled by a
 * whole multiple and its width follows the aspect ratio; an area smaller
 * than the native frame keeps the plain aspect fit.
 */
static void SDL_Libretro_FitRect(const SDL_Libretro* lr, SDL_FRect* rect, bool rotated) {
    SDL_FRect avail = *rect;

    // Nothing to fit into a zero-size area, or when we're stretching it.
    if (avail.w <= 0.0f || avail.h <= 0.0f || lr->fitMode == SDL_LIBRETRO_FIT_STRETCH) return;

    // Fix the aspect ratio.
    float srcAspect = lr->core.aspectRatio;
    if (srcAspect <= 0.0f && lr->core.width > 0 && lr->core.height > 0) {
        srcAspect = (float)lr->core.width / (float)lr->core.height;
    }

    // Letterbox to the effective aspect ratio within the available area.
    float aspect = (rotated && srcAspect > 0.0f) ? 1.0f / srcAspect : srcAspect;
    if (aspect > 0.0f) {
        if (aspect > avail.w / avail.h) {
            rect->h = avail.w / aspect;
            rect->y = avail.y + (avail.h - rect->h) * 0.5f;
        }
        else {
            rect->w = avail.h * aspect;
            rect->x = avail.x + (avail.w - rect->w) * 0.5f;
        }
    }

    // Integer scaling: scale the core's height by a whole multiple and derive
    // its width from the aspect ratio, so non-square pixels keep their shape.
    if (lr->fitMode == SDL_LIBRETRO_FIT_INTEGER && srcAspect > 0.0f && lr->core.height > 0) {
        float unitW = (float)lr->core.height * (rotated ? 1.0f : srcAspect);
        float unitH = (float)lr->core.height * (rotated ? srcAspect : 1.0f);

        // The aspect ratio is an inexact float, so an exact-multiple area may come up short by a fraction of a pixel: allow half a pixel, clamped below.
        int scale = (int)SDL_min((avail.w + 0.5f) / unitW, (avail.h + 0.5f) / unitH);

        // An area smaller than the native frame keeps the aspect fit rather than overflowing it.
        if (scale >= 1) {
            rect->w = SDL_min(unitW * (float)scale, avail.w);
            rect->h = SDL_min(unitH * (float)scale, avail.h);
            rect->x = avail.x + (avail.w - rect->w) * 0.5f;
            rect->y = avail.y + (avail.h - rect->h) * 0.5f;
        }
    }
}

/**
 * Render the libretro context in the given renderer.
 *
 * @param lr the libretro context.
 * @param renderer the renderer to draw into; must not be NULL.
 * @param dstRect the destination rectangle, or NULL to fit within the renderer's logical size, or its current output size when logical presentation is disabled.
 * @returns true on success, false on invalid arguments or if there is nothing to draw yet.
 *
 * @see SDL_Libretro_SetRenderer()
 */
bool SDL_Libretro_Render(SDL_Libretro* lr, SDL_Renderer* renderer, const SDL_FRect* dstRect) {
    if (!lr || !renderer) return false;

    // Adopt the renderer if it changed, was recreated, or isn't initialized.
    if ((renderer != lr->renderer || !lr->core.texture) && !SDL_Libretro_SetRenderer(lr, renderer)) return false;

    // Requires a texture to render.
    if (!lr->core.texture) return false;

    // Determine the destination area: the given rect, or the full render output.
    if (dstRect) {
        lr->core.renderDstRect = *dstRect;
    }
    else {
        // With logical presentation, draw in logical units; otherwise fill
        // the current output (the render target if one is set).
        int w, h;
        SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
        if (!SDL_GetRenderLogicalPresentation(renderer, &w, &h, &mode) ||
            mode == SDL_LOGICAL_PRESENTATION_DISABLED) {
            if (!SDL_GetCurrentRenderOutputSize(renderer, &w, &h)) return false;
        }
        lr->core.renderDstRect = (SDL_FRect){0.0f, 0.0f, (float)w, (float)h};
    }

    // A 90/270 turn swaps the image's on-screen extents.
    bool rotated = (lr->core.rotation & 1) != 0;

    // Fit the destination to optimally fit within the renderer.
    SDL_Libretro_FitRect(lr, &lr->core.renderDstRect, rotated);

    // libretro SET_ROTATION is counter-clockwise, but SDL_RenderTextureRotated's
    // angle is clockwise, so negate it.
    double angle = -(lr->core.rotation * 90.0);

    if (rotated) {
        SDL_FRect dst = lr->core.renderDstRect;
        dst.w = lr->core.renderDstRect.h;
        dst.h = lr->core.renderDstRect.w;
        dst.x = lr->core.renderDstRect.x + (lr->core.renderDstRect.w - dst.w) * 0.5f;
        dst.y = lr->core.renderDstRect.y + (lr->core.renderDstRect.h - dst.h) * 0.5f;
        return SDL_RenderTextureRotated(renderer, lr->core.texture, NULL, &dst, angle, NULL, SDL_FLIP_NONE);
    }

    return SDL_RenderTextureRotated(renderer, lr->core.texture, NULL, &lr->core.renderDstRect, angle, NULL, SDL_FLIP_NONE);
}

/**
 * Gets the width and height of the core's current video frame.
 *
 * @param lr the libretro context.
 * @param w a pointer filled in with the frame width in pixels, or NULL; 0 when `lr` is NULL.
 * @param h a pointer filled in with the frame height in pixels, or NULL; 0 when `lr` is NULL.
 */
void SDL_Libretro_GetSize(const SDL_Libretro* lr, int* w, int* h) {
    if (w) *w = lr ? (int)lr->core.width : 0;
    if (h) *h = lr ? (int)lr->core.height : 0;
}

/**
 * Gets the aspect ratio for the libretro context.
 *
 * @param lr the libretro context.
 * @returns the display aspect ratio reported by the core (width / height), or
 *          0.0f or less when the core did not provide one, in which case the
 *          frame's width / height ratio applies.
 */
float SDL_Libretro_GetAspectRatio(const SDL_Libretro* lr) {
    return lr ? lr->core.aspectRatio : 0.0f;
}

/**
 * Gets the frame rate the core expects to run at.
 *
 * @param lr the libretro context.
 * @returns the core's reported frames per second, or 0.0 if unknown.
 */
double SDL_Libretro_GetFPS(const SDL_Libretro* lr) {
    return lr ? lr->core.fps : 0.0;
}

/**
 * Gets the screen rotation requested by the core.
 *
 * SDL_Libretro_Render() applies this rotation automatically.
 *
 * @param lr the libretro context.
 * @returns the rotation in degrees counter-clockwise: 0, 90, 180 or 270.
 */
int SDL_Libretro_GetRotation(const SDL_Libretro* lr) {
    return lr ? lr->core.rotation * 90 : 0;
}

/**
 * Sets how the frame is fit into the destination rectangle when rendered.
 *
 * @param lr the libretro context.
 * @param mode the fit mode to use.
 * @returns true on success, false on an invalid context or fit mode.
 *
 * @see SDL_Libretro_GetFitMode()
 * @see SDL_Libretro_Render()
 */
bool SDL_Libretro_SetFitMode(SDL_Libretro* lr, SDL_LibretroFitMode mode) {
    if (!lr) return false;
    if ((int)mode < (int)SDL_LIBRETRO_FIT_FIRST || (int)mode >= (int)SDL_LIBRETRO_FIT_COUNT) {
        return SDL_InvalidParamError("mode");
    }
    lr->fitMode = mode;
    return true;
}

/**
 * Gets how the frame is fit into the destination rectangle when rendered.
 *
 * @param lr the libretro context.
 * @returns the current fit mode, or SDL_LIBRETRO_FIT_ASPECT when `lr` is NULL.
 *
 * @see SDL_Libretro_SetFitMode()
 */
SDL_LibretroFitMode SDL_Libretro_GetFitMode(const SDL_Libretro* lr) {
    return lr ? lr->fitMode : SDL_LIBRETRO_FIT_ASPECT;
}

/**
 * Sets the texture scale mode used when the libretro frame is scaled.
 *
 * Applied immediately when a texture exists, and remembered for the next one
 * otherwise. The setting persists across core loads.
 *
 * @param lr the libretro context.
 * @param mode SDL_SCALEMODE_NEAREST, SDL_SCALEMODE_LINEAR, or SDL_SCALEMODE_PIXELART.
 * @returns true on success, false on an invalid context or scale mode.
 */
bool SDL_Libretro_SetScaleMode(SDL_Libretro* lr, SDL_ScaleMode mode) {
    if (!lr) return false;
    bool valid = (mode == SDL_SCALEMODE_NEAREST || mode == SDL_SCALEMODE_LINEAR);
    if (mode == SDL_SCALEMODE_PIXELART) valid = true;
    if (!valid) {
        return SDL_InvalidParamError("mode");
    }
    lr->scaleMode = mode;
    if (lr->core.texture) {
        SDL_SetTextureScaleMode(lr->core.texture, mode);
    }
    return true;
}

/**
 * Gets the texture scale mode used when the libretro frame is scaled.
 *
 * @param lr the libretro context.
 * @returns the current scale mode, or SDL_SCALEMODE_NEAREST when `lr` is NULL.
 *
 * @see SDL_Libretro_SetScaleMode()
 */
SDL_ScaleMode SDL_Libretro_GetScaleMode(const SDL_Libretro* lr) {
    return lr ? lr->scaleMode : SDL_SCALEMODE_NEAREST;
}

#endif /* SDL_LIBRETRO_VIDEO_IMPL_ONCE */
