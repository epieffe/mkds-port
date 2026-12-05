// Sound: the SDL audio callback runs the DS sound driver (port/platform/sound.c) and mixes straight into the device's
// buffer, as the AAudio callback does on Android.
#include "front.h"
#include "guest_if.h"
#include "port.h"

static SDL_AudioDeviceID s_device;
static int s_rate = 48000;

static void callback(void *user, Uint8 *stream, int len) {
    (void) user;
    guest_snd_render((int16_t *) stream, len / 4, s_rate);
}

void audio_start(void) {
    SDL_AudioSpec want = {0}, have;
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    // About 21 ms: small enough for the sound effects to follow the game, large enough for a handheld's slow cores.
    want.samples = 1024;
    want.callback = callback;
    s_device = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!s_device) {
        port_log("audio: cannot open the output (%s): no sound", SDL_GetError());
        return;
    }
    s_rate = have.freq;
    port_log("audio: %d Hz, %d frames per buffer (%s)", have.freq, have.samples, SDL_GetCurrentAudioDriver());
    SDL_PauseAudioDevice(s_device, 0);
}

void audio_stop(void) {
    if (s_device) SDL_CloseAudioDevice(s_device);
    s_device = 0;
}
