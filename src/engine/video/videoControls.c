#include "engine/video/videoControls.h"

void videoControlsRead(VideoControls* controls, const PlatformInput* input, VideoKeys keys) {
    controls->skip |= input->keysPressed[PLATFORM_KEY_ESCAPE] || input->keysPressed[keys.skip];
    controls->togglePause ^= input->keysPressed[PLATFORM_KEY_P];
    controls->seekSteps += input->keysPressed[keys.forward] ? 1 : 0;
    controls->seekSteps -= input->keysPressed[keys.back] ? 1 : 0;
}

bool videoControlsApply(VideoControls* controls, VideoPlayer* player) {
    bool skip = controls->skip;
    if (controls->togglePause) {
        videoPlayerSetPaused(player, !videoPlayerPaused(player));
    }
    if (controls->seekSteps != 0) {
        double target =
            videoPlayerTime(player) + (double)controls->seekSteps * VIDEO_SEEK_STEP_SECONDS;
        videoPlayerSeek(player, target);
    }
    *controls = (VideoControls){0};
    return skip;
}
