/**
 * SDL_libretro_embed.js: embeds the SDL_libretro web (Emscripten) build into any
 * element on a webpage.
 *
 * Serve the files produced by the Emscripten build (SDL_libretro.js,
 * SDL_libretro.wasm and SDL_libretro.data) next to this script,
 * include it, and point it at an element:
 *
 *     <div id="player" style="width: 640px; height: 480px"></div>
 *     <script src="SDL_libretro_embed.js"></script>
 *     <script>
 *         SDL_libretro.embed('#player');
 *     </script>
 *
 * Options for SDL_libretro.embed(target, options):
 *
 *     script     URL of the Emscripten-generated script ('SDL_libretro.js').
 *     arguments  Argument list for SDL_libretro, e.g. ['/cores/core.wasm', '/game.rom'].
 *     pixelated  Keep upscaled pixels crisp instead of smoothed (true).
 *     canvasId   id for the created canvas ('canvas').
 *     onReady    Called with the handle once the runtime is initialized.
 *     onError    Called with an Error when the script fails to load. The canvas
 *                is removed again, so embed() can be retried.
 *
 * The emulator takes keyboard input while its canvas has focus, which clicking
 * it gives, so the rest of the page keeps its keyboard.
 *
 * Returns a handle with { element, canvas, module }. Emscripten builds without
 * MODULARIZE share one global Module, so only one embed can run per page.
 */
(function (global) {
    'use strict';

    var current = null;

    function resolveElement(target) {
        if (typeof target === 'string') {
            return document.querySelector(target);
        }
        return target || null;
    }

    function embed(target, options) {
        options = options || {};
        var element = resolveElement(target);
        if (element == null) {
            throw new Error('SDL_libretro.embed: target element not found');
        }
        if (current != null) {
            throw new Error('SDL_libretro.embed: only one instance can run per page');
        }

        // The canvas SDL attaches to, filling the target element.
        var canvas = document.createElement('canvas');
        canvas.id = options.canvasId || 'canvas';
        canvas.tabIndex = -1;
        canvas.style.display = 'block';
        canvas.style.width = '100%';
        canvas.style.height = '100%';
        if (options.pixelated !== false) {
            canvas.style.imageRendering = 'pixelated';
        }
        canvas.addEventListener('contextmenu', function (event) {
            event.preventDefault();
        });
        // Keys go to the emulator while the canvas has focus, so clicking it
        // takes focus, and the rest of the page keeps its keyboard.
        canvas.addEventListener('pointerdown', function () {
            canvas.focus();
        });
        element.appendChild(canvas);

        // Point SDL at this canvas, for both drawing and keyboard input; by
        // default it looks for "#canvas", and takes the whole page's keys.
        var selector = '#' + CSS.escape(canvas.id);

        var handle = {
            element: element,
            canvas: canvas,
            module: {
                canvas: canvas,
                arguments: options.arguments || [],
                preRun: [function () {
                    // ENV is exported through -sEXPORTED_RUNTIME_METHODS.
                    var env = handle.module.ENV;
                    env.SDL_EMSCRIPTEN_CANVAS_SELECTOR = selector;
                    env.SDL_EMSCRIPTEN_KEYBOARD_ELEMENT = selector;
                }],
                onRuntimeInitialized: function () {
                    if (options.onReady) {
                        options.onReady(handle);
                    }
                }
            }
        };

        // The Emscripten script reads the global Module as its configuration.
        global.Module = handle.module;

        var script = document.createElement('script');
        script.src = options.script || 'SDL_libretro.js';
        script.async = true;
        script.onerror = function () {
            // Nothing started, so undo the setup and let embed() be retried.
            script.remove();
            canvas.remove();
            if (global.Module === handle.module) {
                global.Module = undefined;
            }
            if (current === handle) {
                current = null;
            }
            var error = new Error('SDL_libretro.embed: failed to load ' + script.src);
            if (options.onError) {
                options.onError(error);
            } else {
                console.error(error);
            }
        };
        document.body.appendChild(script);

        current = handle;
        return handle;
    }

    global.SDL_libretro = {
        embed: embed
    };
})(typeof window !== 'undefined' ? window : this);
