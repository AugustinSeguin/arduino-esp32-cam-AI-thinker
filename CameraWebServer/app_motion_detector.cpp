#include "app_motion_detector.h"

#include <stdlib.h>
#include <string.h>

#include "settings.h"

bool MotionDetector::update(const camera_fb_t *frame) {
  bool motion = false;
  if (hasBaseline_ && previousLength_ > 0 && frame->len > SAMPLE_BYTES) {
    const int sizeDiff = abs((int)frame->len - (int)previousLength_);
    const int sizeDiffPercent = 100 * sizeDiff / (int)previousLength_;

    size_t changedBytes = 0;
    for (size_t i = 0; i < SAMPLE_BYTES; i++) {
      if (frame->buf[i] != sample_[i]) changedBytes++;
    }
    const float contentDiffPercent = 100.0f * changedBytes / SAMPLE_BYTES;

    motion = sizeDiffPercent > MOTION_SIZE_DIFF_PERCENT || contentDiffPercent > MOTION_CONTENT_DIFF_PERCENT;
  }

  memcpy(sample_, frame->buf, frame->len < SAMPLE_BYTES ? frame->len : SAMPLE_BYTES);
  previousLength_ = frame->len;
  hasBaseline_ = true;
  return motion;
}
