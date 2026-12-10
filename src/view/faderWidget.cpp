#include "display.h"
#include "../core/controls.h"
#include "fonts/MiscFixed7x13pt7b.h"  // Misc Fixed 7x13 — title/dynamic
#include "fonts/MiscFixed7x13Bpt7b.h" // Misc Fixed 7x13 Bold — title/dynamic
#include "fonts/MiscFixed6x10pt7b.h"  // Misc Fixed 6x10 — compact param name + value
#include "fonts/MiscFixed5x8pt7b.h"   // Misc Fixed 5x8 — button labels

#define DYNAMIC_LAYOUT_BOLD true

FaderLayout faderLayout = LAYOUT_COMPACT;

void FaderWidget::drawSeparators() {
}

FaderWidget::FaderWidget(PicoGFX_SSD1322 &display, const char* initialTitle, int x, int y, int boutonNumber)
    : display(display), value(0), x_offset(x), y_offset(y), boutonNumber(boutonNumber)
{
    strncpy(title, initialTitle, sizeof(title));
    title[sizeof(title)-1] = '\0';
    paramName[0] = '\0';
    buttonName[0] = '\0';
    buttonText[0] = '\0';
}

void FaderWidget::setTitle(const char* txt) {
    strncpy(title, txt, sizeof(title));
    title[sizeof(title)-1] = '\0';
    drawFader();
    _dirty = true;
}

void FaderWidget::setParamName(const char* txt) {
    dimmed = (txt[0] == '~');
    const char* name = dimmed ? txt + 1 : txt;

    char defaultBuf[24];
    if (strcmp(name, "---") == 0 && controls.getPreset() < 6) {
        MidiControl& enc = controls.getEncoder(boutonNumber);
        snprintf(defaultBuf, sizeof(defaultBuf), "CC%d/%d", enc.number, enc.channel + 1);
        name = defaultBuf;
    }

    strncpy(paramName, name, sizeof(paramName));
    paramName[sizeof(paramName)-1] = '\0';
    disabled = (strcmp(name, "---") == 0);
    if (disabled && controls.getPreset() == 25) {
        dimmed = true;
        value = 63;
    }
    if (!valueOnly && !showingValue) {
        if(faderLayout == LAYOUT_DYNAMIC) {
            strncpy(title, name, sizeof(title));
            title[sizeof(title)-1] = '\0';
        }
    }
    if (isQuantized && numQuantizedItems >= 2)
        drawFader();
    else if (faderLayout == LAYOUT_DYNAMIC)
        drawTitle();
    else
        drawFader();
    _dirty = true;
}

void FaderWidget::setButtonName(const char* txt) {
    char defaultBuf[24];
    if (strcmp(txt, "---") == 0 && controls.getPreset() < 6) {
        MidiControl& btn = controls.getButtonShort(boutonNumber);
        snprintf(defaultBuf, sizeof(defaultBuf), "CC%d/%d", btn.number, btn.channel + 1);
        txt = defaultBuf;
    }
    strncpy(buttonName, txt, sizeof(buttonName));
    buttonName[sizeof(buttonName)-1] = '\0';
    strncpy(buttonText, txt, sizeof(buttonText));
    drawButtonName(txt, buttonHeld);
}

void FaderWidget::updateButtonName(bool state) {
    buttonState = state;
    drawButtonName(buttonText, state);
}

void FaderWidget::showParamName() {
    if (valueOnly) return;
    showingValue = false;
    if(faderLayout == LAYOUT_DYNAMIC)
        setTitle(paramName);
    else
        drawFader();
}

void FaderWidget::drawTitle() {
    int area_x = x_offset;
    int area_y = y_offset + ((boutonNumber > 3) ? 0 : 10);
    int area_w = 128;
    int area_h = 16;

    display.fillRect(area_x, area_y, area_w, area_h, 0);

    display.setFont(DYNAMIC_LAYOUT_BOLD ? &MiscFixed7x13Bpt7b : &MiscFixed7x13pt7b);
    display.setTextWrap(false);
    if(strcmp(paramName, "******") != 0){
        char truncated[20];
        strncpy(truncated, title, sizeof(truncated));
        truncated[sizeof(truncated)-1] = '\0';
        while (strlen(truncated) > 1 && getStrWidth(display, truncated) > 128)
            truncated[strlen(truncated)-1] = '\0';
        int param_width = getStrWidth(display, truncated);
        int param_x = x_offset + (128 - param_width) / 2;
        int param_y = y_offset + ((boutonNumber > 3) ? 12 : 22);
        display.setCursor(param_x, param_y);
        display.setTextColor(dimmed ? 6 : 15);
        display.print(truncated);
    }
    display.setFont(NULL);
    display.setTextWrap(true);
    drawSeparators();
}

void FaderWidget::drawFader() {
    _dirty = false;
    if (isQuantized && numQuantizedItems >= 2) {
        drawFaderQuantized();
        return;
    }
    if(faderLayout == LAYOUT_COMPACT)
        drawFaderCompact();
    else
        drawFaderDynamic();
}

void FaderWidget::setQuantized(uint8_t numItems) {
    isQuantized = (numItems >= 2);
    numQuantizedItems = numItems;
    drawFader();
    _dirty = true;
}

void FaderWidget::drawFaderQuantized() {
    int area_x = x_offset;
    int area_y = y_offset + ((boutonNumber > 3) ? 0 : 10);
    int area_w = 128;
    int area_h = 22;

    display.fillRect(area_x, area_y, area_w, area_h, 0);
    if (strcmp(paramName, "---") == 0 || strcmp(paramName, "******") == 0)
        return;

    int color = dimmed ? 6 : 15;
    uint8_t N = numQuantizedItems;
    int item_idx = (int)roundf((float)value / 127.0f * (float)(N - 1));

    if (faderLayout == LAYOUT_DYNAMIC) {
        // Centered param name / value (same as drawFaderDynamic)
        const char* displayText = showingValue ? title : paramName;
        display.setFont(DYNAMIC_LAYOUT_BOLD ? &MiscFixed7x13Bpt7b : &MiscFixed7x13pt7b);
        display.setTextColor(color);
        int text_width = getStrWidth(display, displayText);
        int TEXT_MAX = area_w;
        if (text_width <= TEXT_MAX) {
            display.setCursor(area_x + (area_w - text_width) / 2, area_y + 11);
            display.print(displayText);
        } else {
            char truncated[20];
            strncpy(truncated, displayText, sizeof(truncated));
            truncated[sizeof(truncated)-1] = '\0';
            while (strlen(truncated) > 1 && getStrWidth(display, truncated) > TEXT_MAX)
                truncated[strlen(truncated)-1] = '\0';
            display.setCursor(area_x + 4, area_y + 11);
            display.print(truncated);
        }
        display.setFont(NULL);

        // Rectangles at bottom, replacing the fader bar
        int MARGIN = 5;
        int rects_w = area_w - 2 * MARGIN;
        int rect_h = 6;
        int rect_y = area_y + 15;
        int gap = (N > 10) ? 1 : 2;
        int rect_w = ((int)rects_w - (int)(N - 1) * gap) / (int)N;
        if (rect_w < 2) rect_w = 2;
        int total_w = (int)N * rect_w + (int)(N - 1) * gap;
        int rx0 = area_x + MARGIN + (rects_w - total_w) / 2;

        for (int i = 0; i < (int)N; i++) {
            int rx = rx0 + i * (rect_w + gap);
            if (i == item_idx)
                display.fillRect(rx, rect_y, rect_w, rect_h, dimmed ? 8 : 15);
            else
                display.drawRect(rx, rect_y, rect_w, rect_h, 4);
        }
    } else {
        drawFaderCompact();
    }

    drawSeparators();
}

void FaderWidget::drawFaderDynamic() {
    int area_x = x_offset;
    int area_y = y_offset + ((boutonNumber > 3) ? 0 : 10);
    int area_w = 128;
    int area_h = 22;

    display.fillRect(area_x, area_y, area_w, area_h, 0);
    if (disabled && !dimmed) return;

    int BAR_W = 100;
    int BAR_H = 5;
    int BAR_X = area_x + (area_w - BAR_W) / 2;
    int BAR_Y = area_y;
    int FADER_H = 5;

    const char* displayText = (showingValue && !disabled) ? title : paramName;
    int color = dimmed ? 6 : 15;

    if(strcmp(paramName, "******") != 0){
        {
            int fillWidth = map(value, 0, 127, 0, BAR_W - 2);
            int fader_y = BAR_Y + BAR_H - FADER_H - 1 + 16;
            display.drawRoundRect(BAR_X, fader_y, BAR_W, FADER_H, BUTTON_CORNER, BUTTON_BORDER_COLOR);
            if (fillWidth > 0)
                display.fillRect(BAR_X + 1, fader_y + 1, fillWidth, FADER_H - 2, dimmed ? 6 : 15);
        }

        display.setFont(DYNAMIC_LAYOUT_BOLD ? &MiscFixed7x13Bpt7b : &MiscFixed7x13pt7b);
        display.setTextWrap(false);
        int text_width = getStrWidth(display, displayText);
        int text_y = BAR_Y + 11;
        int TEXT_MAX = area_w;

        if (text_width <= TEXT_MAX) {
            int text_x = area_x + (area_w - text_width) / 2;
            display.setCursor(text_x, text_y);
            display.setTextColor(color);
            display.print(displayText);
        } else {
            char truncated[20];
            strncpy(truncated, displayText, sizeof(truncated));
            truncated[sizeof(truncated)-1] = '\0';
            while (strlen(truncated) > 1 && getStrWidth(display, truncated) > TEXT_MAX) {
                truncated[strlen(truncated)-1] = '\0';
            }
            display.setCursor(area_x + 4, text_y);
            display.setTextColor(color);
            display.print(truncated);
        }
        display.setFont(NULL);
    }
    drawSeparators();
}

void FaderWidget::drawFaderCompact() {
    int area_x = x_offset;
    int area_y = y_offset + ((boutonNumber > 3) ? 0 : 10);
    int area_w = 128;
    int area_h = 22;

    display.fillRect(area_x, area_y, area_w, area_h, 0);
    if (disabled && !dimmed) return;

    bool inactive = disabled || dimmed;
    int color = inactive ? 6 : 15;

    if(strcmp(paramName, "******") != 0){
        int MARGIN = 4;
        int GAP = 2;
        int TPAD = 2;
        int col_name_w = 48;
        int col_pie_w  = 20;
        int col_val_w  = 48;
        int col_name_x = area_x + MARGIN;
        int col_pie_x  = col_name_x + col_name_w + GAP;
        int col_val_x  = col_pie_x + col_pie_w + GAP;

        // --- Left: param name, right-justified, 2 lines max ---
        display.setFont(&MiscFixed6x10pt7b);
        int textW = col_name_w - TPAD * 2;
        int maxChars = textW / 6;
        int len = strlen(paramName);

        display.setTextColor(color);
        if(len <= maxChars) {
            int w = getStrWidth(display, paramName);
            display.setCursor(col_name_x + col_name_w - TPAD - w, area_y + 14);
            display.print(paramName);
        } else {
            char line1[21], line2[21];
            int brk = -1;
            for(int i = 0; i < len && i < maxChars; i++)
                if(paramName[i] == ' ') brk = i;
            if(brk > 0) {
                strncpy(line1, paramName, brk);
                line1[brk] = '\0';
                strncpy(line2, paramName + brk + 1, sizeof(line2) - 1);
                line2[sizeof(line2)-1] = '\0';
            } else {
                strncpy(line1, paramName, maxChars);
                line1[maxChars] = '\0';
                strncpy(line2, paramName + maxChars, sizeof(line2) - 1);
                line2[sizeof(line2)-1] = '\0';
            }
            if((int)strlen(line2) > maxChars) line2[maxChars] = '\0';

            int w1 = getStrWidth(display, line1);
            int w2 = getStrWidth(display, line2);
            display.setCursor(col_name_x + col_name_w - TPAD - w1, area_y + 9);
            display.print(line1);
            display.setCursor(col_name_x + col_name_w - TPAD - w2, area_y + 18);
            display.print(line2);
        }

        // --- Center: knob arc indicator ---
        int pie_cx = col_pie_x + col_pie_w / 2;
        int pie_cy = area_y + area_h / 2;
        int arc_r = 9;

        float start_rad = 2.3562f;   // 135°
        float sweep = 4.7124f;       // 270°
        float val_rad = start_rad + (value / 127.0f) * sweep;

        display.drawCircle(pie_cx, pie_cy, arc_r, color);
        // Erase the 90° gap at the bottom of the arc
        {
            float gap_start = 0.7854f;  // 45°
            float gap_end = start_rad;  // 135°
            for(float a = gap_start; a <= gap_end; a += 0.02f) {
                int px = pie_cx + (int)roundf(cosf(a) * arc_r);
                int py = pie_cy + (int)roundf(sinf(a) * arc_r);
                display.drawPixel(px, py, 0);
            }
        }

        if(!disabled) {
            // Needle: quantized to 48 positions
            int needle_step = (int)roundf(value * 48.0f / 127.0f);
            float q_rad = start_rad + (needle_step / 48.0f) * sweep;
            int nx2 = pie_cx + (int)roundf(cosf(q_rad) * (arc_r - 2));
            int ny2 = pie_cy + (int)roundf(sinf(q_rad) * (arc_r - 2));
            display.drawLine(pie_cx, pie_cy, nx2, ny2, color);
        }

        // --- Right: param value, left-justified, 2 lines max ---
        display.setFont(&MiscFixed6x10pt7b);
        const char* valText = disabled ? "---" : title;
        int valCharW = 6;
        int valMaxChars = (col_val_w - TPAD * 2) / valCharW;
        int vlen = strlen(valText);

        display.setTextColor(color);
        if(vlen <= valMaxChars) {
            display.setCursor(col_val_x + TPAD, area_y + 14);
            display.print(valText);
        } else {
            char vl1[21], vl2[21];
            int vbrk = -1;
            for(int i = 0; i < vlen && i < valMaxChars; i++)
                if(valText[i] == ' ') vbrk = i;
            if(vbrk > 0) {
                strncpy(vl1, valText, vbrk);
                vl1[vbrk] = '\0';
                strncpy(vl2, valText + vbrk + 1, sizeof(vl2) - 1);
                vl2[sizeof(vl2)-1] = '\0';
            } else {
                strncpy(vl1, valText, valMaxChars);
                vl1[valMaxChars] = '\0';
                strncpy(vl2, valText + valMaxChars, sizeof(vl2) - 1);
                vl2[sizeof(vl2)-1] = '\0';
            }
            if((int)strlen(vl2) > valMaxChars) vl2[valMaxChars] = '\0';
            display.setCursor(col_val_x + TPAD, area_y + 9);
            display.print(vl1);
            display.setCursor(col_val_x + TPAD, area_y + 18);
            display.print(vl2);
        }
        display.setFont(NULL);
    }
    drawSeparators();
}

void FaderWidget::drawPresetButton(const char* line1, const char* line2, bool selected) {
    display.fillRect(x_offset, y_offset, 128, 32, 0);

    int btn_x = x_offset + 2;
    int btn_y = y_offset + 3;
    int btn_w = 124;
    int btn_h = 26;

    if (selected)
        display.fillRoundRect(btn_x, btn_y, btn_w, btn_h, BUTTON_CORNER, 15);
    else
        display.drawRoundRect(btn_x, btn_y, btn_w, btn_h, BUTTON_CORNER, BUTTON_BORDER_COLOR);

    int textColor = selected ? 0 : 15;
    bool twoLines = (line2 && line2[0] != '\0');

    display.setFont(&MiscFixed6x10pt7b);
    display.setTextColor(textColor);
    if (twoLines) {
        int tw1 = getStrWidth(display, line1);
        display.setCursor(btn_x + (btn_w - tw1) / 2, btn_y + 10);
        display.print(line1);
        int tw2 = getStrWidth(display, line2);
        display.setCursor(btn_x + (btn_w - tw2) / 2, btn_y + 21);
        display.print(line2);
    } else {
        int tw = getStrWidth(display, line1);
        display.setCursor(btn_x + (btn_w - tw) / 2, btn_y + (btn_h + 8) / 2);
        display.print(line1);
    }
    display.setFont(NULL);
}

void FaderWidget::drawButtonName(const char* txt, bool state) {
    char upper[20];
    for (size_t i = 0; txt[i] && i < sizeof(upper) - 1; i++) {
        upper[i] = toupper(txt[i]);
        upper[i + 1] = '\0';
    }
    txt = upper;

    int area_y = y_offset + ((boutonNumber > 3) ? 22 : 0);
    int area_h = 10;
    int btn_x = x_offset + 32;
    int btn_w = 64;

    int clear_x, clear_w;
    if (x_offset == 0) {
        clear_x = 0;
        clear_w = 96;
    } else {
        clear_x = 160;
        clear_w = 96;
    }
    display.fillRect(clear_x, area_y, clear_w, area_h, 0);

    display.setFont(&MiscFixed5x8pt7b);
    int tw = getStrWidth(display, txt);

    int textColor;
    if (state) {
        display.fillRoundRect(btn_x, area_y, btn_w, area_h, BUTTON_CORNER, 15);
        textColor = 0;
    } else {
        textColor = 15;
    }

    if (tw <= btn_w - 4) {
        int text_x = btn_x + (btn_w - tw) / 2;
        display.setCursor(text_x, area_y + 8);
        display.setTextColor(textColor);
        display.print(txt);
    } else {
        char truncated[20];
        strncpy(truncated, txt, sizeof(truncated));
        truncated[sizeof(truncated)-1] = '\0';
        while (strlen(truncated) > 1 && getStrWidth(display, truncated) > btn_w - 4) {
            truncated[strlen(truncated)-1] = '\0';
        }
        display.setCursor(btn_x + 2, area_y + 8);
        display.setTextColor(textColor);
        display.print(truncated);
    }

    display.setFont(NULL);
    display.drawRoundRect(btn_x, area_y, btn_w, area_h, BUTTON_CORNER, BUTTON_BORDER_COLOR);
    drawSeparators();
}

void FaderWidget::updateTitle(const char* txt) {
    if (strcmp(txt, "Disabled") == 0 || strcmp(txt, "---") == 0)
        disabled = true;
    strncpy(title, txt, sizeof(title));
    title[sizeof(title)-1] = '\0';
    if (valueOnly)
        showingValue = true;
    _dirty = true;
}

void FaderWidget::setValue(int val) {
    if (disabled && dimmed) return;
    value = constrain(val, 0, 127);
    _dirty = true;
}

void FaderWidget::setEmpty() {
    value = 0;
    draw();
}

void FaderWidget::draw() {
    int area_x = x_offset;
    int area_y = y_offset;
    int area_w = 128;
    int area_h = 44;
    display.fillRect(area_x, area_y, area_w, area_h, 0);

    drawFader();
    drawButtonName(buttonText, buttonState || buttonHeld);
    drawSeparators();

}
