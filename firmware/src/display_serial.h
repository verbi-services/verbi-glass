// The captions on the serial port: the display of a board that has none. Also the smallest example of a
// display there is.
//   >> the text of a new piece
//   >>+ what was added to the piece before (its end mark)
//   == the status line, whenever it changes
#pragma once
#include "display.h"

class SerialDisplay : public Display {
public:
    bool begin() override { return true; }
    void captionsChanged(const CaptionView &view) override;
    void statusChanged(const Status &status) override;
    void service(uint32_t) override {}

private:
    static const int kSeen = 8;     // the newest pieces and what was printed of each
    int32_t seenId_[kSeen] = {};
    String seenText_[kSeen];
    int32_t newest_ = 0;            // the highest id printed
    bool asHeard_ = false;
    String status_;
};
