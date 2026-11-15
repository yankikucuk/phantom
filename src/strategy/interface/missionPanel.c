#include "strategy/interface/missionPanel.h"

/* The boxes keep this distance from the edges of the map area and this padding inside. */
static const float EDGE_GAP = 12.0F;
static const float PADDING = 10.0F;
static const float OBJECTIVES_WIDTH = 320.0F;
/* An objective's mark is a square of this size, and its text starts after it. */
static const float MARK_SIZE = 10.0F;
static const float MARK_ROOM = 20.0F;
static const float WIDEST_MESSAGE = 560.0F;
/* An objective or a message breaks into at most this many lines. */
static const uint32_t MOST_LINES = 3;
/* The banner's words are written at this many times the heading role's size. */
static const uint32_t BANNER_SCALE = 2;

static const Color BOX_BACK = {14, 15, 18, 205};
static const Color TITLE = {240, 242, 246, 255};
static const Color TEXT = {226, 228, 232, 255};
static const Color FAINT_TEXT = {150, 154, 162, 255};
static const Color MARK_OPEN = {200, 204, 212, 255};
static const Color MARK_DONE = {110, 210, 100, 255};
static const Color MARK_FAILED = {235, 80, 60, 255};
static const Color BANNER_WON = {250, 228, 120, 255};
static const Color BANNER_LOST = {245, 92, 72, 255};

static uint32_t sizeOf(const Fonts* fonts, FontRole role) {
    return fonts == NULL ? 0 : fontsSize(fonts, role);
}

/* Counts the lines that a text takes in the width, at most the limit of lines. */
static uint32_t lineCount(const Fonts* fonts, const char* text, float width) {
    if (fonts == NULL) {
        return 1;
    }
    uint32_t size = fontsSize(fonts, FONT_ROLE_TEXT);
    uint32_t count = fontsWrap(fonts, FONT_ROLE_TEXT, size, text, width, NULL, 0);
    return count < MOST_LINES ? (count > 0 ? count : 1) : MOST_LINES;
}

/* Adds an objective's mark: an open square with a dark middle, or a filled green or red one. */
static void addMark(PanelList* panel, float left, float top, uint8_t state) {
    PanelBox mark = panelBox(left, top, MARK_SIZE, MARK_SIZE);
    if (state == MISSION_OBJECTIVE_OPEN) {
        panelAddBox(panel, mark, MARK_OPEN);
        panelAddBox(panel, panelBox(left + 2.0F, top + 2.0F, MARK_SIZE - 4.0F, MARK_SIZE - 4.0F),
                    BOX_BACK);
        return;
    }
    panelAddBox(panel, mark, state == MISSION_OBJECTIVE_DONE ? MARK_DONE : MARK_FAILED);
}

/* Describes the title and the objectives in a box at the top left of the map area. */
static void describeObjectives(const InterfaceView* view, const MissionStatus* status,
                               PanelList* panel) {
    const Fonts* fonts = view->fonts;
    uint32_t textSize = sizeOf(fonts, FONT_ROLE_TEXT);
    uint32_t titleSize = sizeOf(fonts, FONT_ROLE_HEADING);
    float lineHeight = panelLineHeight(fonts, FONT_ROLE_TEXT, textSize);
    float titleHeight = panelLineHeight(fonts, FONT_ROLE_HEADING, titleSize);
    float textWidth = OBJECTIVES_WIDTH - 2.0F * PADDING - MARK_ROOM;
    float height = 2.0F * PADDING + titleHeight + 4.0F;
    for (uint32_t number = 0; number < status->objectiveCount; number++) {
        height += lineHeight * (float)lineCount(fonts, status->objectives[number].text, textWidth);
    }
    panelAddBox(panel, panelBox(EDGE_GAP, EDGE_GAP, OBJECTIVES_WIDTH, height), BOX_BACK);
    float left = EDGE_GAP + PADDING;
    float top = EDGE_GAP + PADDING;
    const char* title = status->title[0] != '\0' ? status->title : "Objectives";
    panelAddText(panel, FONT_ROLE_HEADING, titleSize, title, left, top, TITLE);
    top += titleHeight + 4.0F;
    for (uint32_t number = 0; number < status->objectiveCount; number++) {
        const MissionObjective* objective = &status->objectives[number];
        addMark(panel, left, top + (lineHeight - MARK_SIZE) / 2.0F, objective->state);
        Color color = objective->state == MISSION_OBJECTIVE_FAILED ? FAINT_TEXT : TEXT;
        uint32_t lines =
            panelAddWrappedText(panel, fonts, FONT_ROLE_TEXT, textSize, objective->text,
                                left + MARK_ROOM, top, textWidth, MOST_LINES, color);
        top += lineHeight * (float)(lines > 0 ? lines : 1);
    }
}

/*
 * Describes the messages that still show, in bands at the bottom of the map
 * area, the newest at the bottom. A message fades out in its last second.
 */
static void describeMessages(const InterfaceView* view, const MissionStatus* status, float mapWidth,
                             PanelList* panel) {
    const Fonts* fonts = view->fonts;
    uint32_t tick = view->snapshot->tick;
    uint32_t fadeTicks = view->definitions->ticksPerSecond;
    uint32_t textSize = sizeOf(fonts, FONT_ROLE_TEXT);
    float lineHeight = panelLineHeight(fonts, FONT_ROLE_TEXT, textSize);
    float width =
        mapWidth - 4.0F * EDGE_GAP < WIDEST_MESSAGE ? mapWidth - 4.0F * EDGE_GAP : WIDEST_MESSAGE;
    float bottom = view->windowHeight - EDGE_GAP;
    for (uint32_t number = status->messageCount; number-- > 0;) {
        const MissionMessage* message = &status->messages[number];
        if (tick < message->shownTick || tick >= message->endTick) {
            continue;
        }
        uint32_t left = message->endTick - tick;
        float fade = left < fadeTicks ? (float)left / (float)fadeTicks : 1.0F;
        float height = lineHeight * (float)lineCount(fonts, message->text, width) + PADDING;
        PanelBox band = panelBox((mapWidth - width) / 2.0F - PADDING, bottom - height,
                                 width + 2.0F * PADDING, height);
        Color back = BOX_BACK;
        back.alpha = (uint8_t)((float)back.alpha * fade);
        Color text = TEXT;
        text.alpha = (uint8_t)(255.0F * fade);
        panelAddBox(panel, band, back);
        panelAddWrappedText(panel, fonts, FONT_ROLE_TEXT, textSize, message->text,
                            band.left + PADDING, band.top + PADDING / 2.0F, width, MOST_LINES,
                            text);
        bottom = band.top - 6.0F;
    }
}

/* Describes the banner that tells the local player how the mission ended. */
static void describeOutcome(const InterfaceView* view, uint8_t outcome, float mapWidth,
                            PanelList* panel) {
    const Fonts* fonts = view->fonts;
    bool won = outcome == MISSION_WON;
    const char* words = won ? "Mission accomplished" : "Mission failed";
    uint32_t size = sizeOf(fonts, FONT_ROLE_HEADING) * BANNER_SCALE;
    float height = panelLineHeight(fonts, FONT_ROLE_HEADING, size) + 2.0F * PADDING;
    PanelBox banner = panelBox(0.0F, (view->windowHeight - height) / 2.0F, mapWidth, height);
    panelAddBox(panel, banner, BOX_BACK);
    panelAddCentredText(panel, fonts, FONT_ROLE_HEADING, size, words, banner,
                        won ? BANNER_WON : BANNER_LOST);
}

void missionPanelDescribe(const InterfaceView* view, uint8_t player, float mapWidth,
                          PanelList* panel) {
    const MissionStatus* status = view->mission;
    if (status == NULL) {
        return;
    }
    describeObjectives(view, status, panel);
    describeMessages(view, status, mapWidth, panel);
    if (status->over && status->outcomes[player] != MISSION_UNDECIDED) {
        describeOutcome(view, status->outcomes[player], mapWidth, panel);
    }
}
