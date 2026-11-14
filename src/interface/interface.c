#include "interface/interface.h"

#include <math.h>

/* The view scrolls as far per second as eighteen cell edges are long on the screen. */
static const float SCROLL_SPEED = 18.0F;

/* The mouse scrolls the view within this many pixels of the window's edge. */
static const float SCROLL_EDGE = 8.0F;

/* A drag shorter than this many pixels counts as a click. */
static const float CLICK_DISTANCE = 4.0F;

/* An entity can be clicked at least this many pixels from its centre. */
static const float SMALLEST_HIT_RADIUS = 8.0F;

/* The marker of an order fades out over this many seconds. */
static const float MARKER_SECONDS = 0.6F;

/*
 * The arrow keys are bound to the directions in which they scroll, on the
 * screen, so the picture slides the same way in every view.
 */
typedef struct ScrollBinding {
    PlatformKey key;
    float x;
    float y;
} ScrollBinding;

static const ScrollBinding SCROLL_BINDINGS[] = {
    {PLATFORM_KEY_LEFT, -1.0F, 0.0F},
    {PLATFORM_KEY_RIGHT, 1.0F, 0.0F},
    {PLATFORM_KEY_UP, 0.0F, -1.0F},
    {PLATFORM_KEY_DOWN, 0.0F, 1.0F},
};

void interfaceCreate(Interface* interface, uint8_t localPlayer) {
    *interface = (Interface){.localPlayer = localPlayer};
}

static void scroll(const PlatformInput* input, Camera* camera, float seconds) {
    float directionX = 0.0F;
    float directionY = 0.0F;
    for (size_t index = 0; index < sizeof SCROLL_BINDINGS / sizeof SCROLL_BINDINGS[0]; index++) {
        if (input->keys[SCROLL_BINDINGS[index].key]) {
            directionX += SCROLL_BINDINGS[index].x;
            directionY += SCROLL_BINDINGS[index].y;
        }
    }
    if (input->mouseInWindow) {
        directionX -= input->mouseX < SCROLL_EDGE ? 1.0F : 0.0F;
        directionX += input->mouseX > camera->viewWidth - SCROLL_EDGE ? 1.0F : 0.0F;
        directionY -= input->mouseY < SCROLL_EDGE ? 1.0F : 0.0F;
        directionY += input->mouseY > camera->viewHeight - SCROLL_EDGE ? 1.0F : 0.0F;
    }
    float distance = SCROLL_SPEED * camera->pixelsPerCell * seconds;
    cameraScroll(camera, directionX * distance, directionY * distance);
}

static float fixedToFloat(Fixed value) {
    return (float)value / (float)FIXED_ONE;
}

static ScreenPoint screenPosition(const Camera* camera, const EntityView* entity) {
    return cameraToScreen(camera, fixedToFloat(entity->position.x),
                          fixedToFloat(entity->position.y), fixedToFloat(entity->position.z));
}

/*
 * Tells whether a screen point lies on the entity as it is drawn. A
 * building is hit when the ground under the point lies in its footprint,
 * which works in every view, and a unit when the point is near its centre.
 */
static bool isUnderPoint(const Camera* camera, const InterfaceView* view, const EntityView* entity,
                         ScreenPoint point) {
    const EntityDefinition* type = &view->definitions->entityTypes[entity->entityType];
    if (type->components & COMPONENT_BUILDING) {
        float x = 0.0F;
        float y = 0.0F;
        cameraPickGround(camera, point, &x, &y);
        return fabsf(x - fixedToFloat(entity->position.x)) <= (float)type->building.width / 2.0F &&
               fabsf(y - fixedToFloat(entity->position.y)) <= (float)type->building.height / 2.0F;
    }
    ScreenPoint centre = screenPosition(camera, entity);
    float radius = fmaxf(fixedToFloat(type->radius) * camera->pixelsPerCell, SMALLEST_HIT_RADIUS);
    float deltaX = point.x - centre.x;
    float deltaY = point.y - centre.y;
    return deltaX * deltaX + deltaY * deltaY <= radius * radius;
}

/* Finds the entity under a point, owned by the player or not, or returns NULL. */
static const EntityView* entityUnderPoint(const Camera* camera, const InterfaceView* view,
                                          ScreenPoint point, uint8_t player, bool owned) {
    const EntityView* found = NULL;
    for (uint32_t index = 0; index < view->snapshot->entityCount; index++) {
        const EntityView* entity = &view->snapshot->entities[index];
        if ((entity->owner == player) == owned && isUnderPoint(camera, view, entity, point)) {
            /* Later entities are drawn on top, so the last one found is the one seen. */
            found = entity;
        }
    }
    return found;
}

static bool isSelected(const Interface* interface, Handle entity) {
    for (uint32_t index = 0; index < interface->selectionCount; index++) {
        if (handleEquals(interface->selection[index], entity)) {
            return true;
        }
    }
    return false;
}

static void addToSelection(Interface* interface, Handle entity) {
    if (interface->selectionCount < INTERFACE_MAX_SELECTION && !isSelected(interface, entity)) {
        interface->selection[interface->selectionCount++] = entity;
    }
}

/* Keeps only the selected entities that still exist. */
static void forgetTheDead(Interface* interface, const WorldSnapshot* snapshot) {
    uint32_t kept = 0;
    for (uint32_t index = 0; index < interface->selectionCount; index++) {
        Handle entity = interface->selection[index];
        for (uint32_t entry = 0; entry < snapshot->entityCount; entry++) {
            if (handleEquals(snapshot->entities[entry].entity, entity)) {
                interface->selection[kept++] = entity;
                break;
            }
        }
    }
    interface->selectionCount = kept;
}

static void selectByClick(Interface* interface, const Camera* camera, const InterfaceView* view,
                          ScreenPoint point, bool adding) {
    const EntityView* entity = entityUnderPoint(camera, view, point, interface->localPlayer, true);
    if (!adding) {
        interface->selectionCount = 0;
    }
    if (entity != NULL) {
        addToSelection(interface, entity->entity);
    }
}

/* Selects the player's units inside the box. Buildings are skipped when units are inside. */
static void selectByBox(Interface* interface, const Camera* camera, const InterfaceView* view,
                        bool adding) {
    float left = fminf(interface->dragStart.x, interface->dragNow.x);
    float right = fmaxf(interface->dragStart.x, interface->dragNow.x);
    float top = fminf(interface->dragStart.y, interface->dragNow.y);
    float bottom = fmaxf(interface->dragStart.y, interface->dragNow.y);
    if (!adding) {
        interface->selectionCount = 0;
    }
    for (int pass = 0; pass < 2; pass++) {
        uint32_t wanted = pass == 0 ? COMPONENT_MOVEMENT : COMPONENT_BUILDING;
        for (uint32_t index = 0; index < view->snapshot->entityCount; index++) {
            const EntityView* entity = &view->snapshot->entities[index];
            const EntityDefinition* type = &view->definitions->entityTypes[entity->entityType];
            ScreenPoint centre = screenPosition(camera, entity);
            if (entity->owner == interface->localPlayer && (type->components & wanted) &&
                centre.x >= left && centre.x <= right && centre.y >= top && centre.y <= bottom) {
                addToSelection(interface, entity->entity);
            }
        }
        if (interface->selectionCount > 0) {
            return;
        }
    }
}

/* Queues the order for the selection, split into commands of at most COMMAND_MAX_ENTITIES. */
static void queueOrder(Interface* interface, const InterfaceView* view, Command order) {
    order.tick = view->snapshot->tick + 1;
    order.player = interface->localPlayer;
    for (uint32_t first = 0; first < interface->selectionCount; first += COMMAND_MAX_ENTITIES) {
        uint32_t count = interface->selectionCount - first;
        order.entityCount = (uint16_t)(count < COMMAND_MAX_ENTITIES ? count : COMMAND_MAX_ENTITIES);
        for (uint16_t number = 0; number < order.entityCount; number++) {
            order.entities[number] = interface->selection[first + number];
        }
        order.sequence = interface->nextSequence++;
        commandQueuePush(view->queue, &order);
    }
}

static void showMarker(Interface* interface, float x, float y, bool attack) {
    interface->markerVisible = true;
    interface->markerIsAttack = attack;
    interface->markerX = x;
    interface->markerY = y;
    interface->markerAge = 0.0F;
}

static void giveOrder(Interface* interface, const Camera* camera, const InterfaceView* view,
                      ScreenPoint point) {
    if (interface->selectionCount == 0 || view->queue == NULL) {
        return;
    }
    const EntityView* enemy = entityUnderPoint(camera, view, point, interface->localPlayer, false);
    if (enemy != NULL) {
        queueOrder(interface, view,
                   (Command){.type = COMMAND_ATTACK, .targetEntity = enemy->entity});
        showMarker(interface, fixedToFloat(enemy->position.x), fixedToFloat(enemy->position.y),
                   true);
        return;
    }
    float x = 0.0F;
    float y = 0.0F;
    if (!cameraPickGround(camera, point, &x, &y)) {
        return;
    }
    Fixed fixedX = (Fixed)lroundf(x * (float)FIXED_ONE);
    Fixed fixedY = (Fixed)lroundf(y * (float)FIXED_ONE);
    queueOrder(interface, view,
               (Command){.type = COMMAND_MOVE, .targetPosition = {fixedX, fixedY, 0}});
    showMarker(interface, x, y, false);
}

static void handleMouse(Interface* interface, const PlatformInput* input, const Camera* camera,
                        const InterfaceView* view) {
    ScreenPoint mouse = {input->mouseX, input->mouseY};
    bool adding = input->keys[PLATFORM_KEY_SHIFT];
    if (input->leftPressed) {
        interface->dragging = true;
        interface->dragStart = mouse;
    }
    interface->dragNow = mouse;
    if (interface->dragging && (input->leftReleased || !input->leftDown)) {
        interface->dragging = false;
        float dragX = mouse.x - interface->dragStart.x;
        float dragY = mouse.y - interface->dragStart.y;
        if (dragX * dragX + dragY * dragY < CLICK_DISTANCE * CLICK_DISTANCE) {
            selectByClick(interface, camera, view, mouse, adding);
        } else {
            selectByBox(interface, camera, view, adding);
        }
    }
    if (input->rightPressed) {
        giveOrder(interface, camera, view, mouse);
    }
}

void interfaceUpdate(Interface* interface, const PlatformInput* input, Camera* camera,
                     const InterfaceView* view, float seconds) {
    scroll(input, camera, seconds);
    forgetTheDead(interface, view->snapshot);
    handleMouse(interface, input, camera, view);
    interface->markerAge += seconds;
    if (interface->markerAge >= MARKER_SECONDS) {
        interface->markerVisible = false;
    }
}

void interfaceOverlay(const Interface* interface, RenderOverlay* overlay) {
    float dragX = interface->dragNow.x - interface->dragStart.x;
    float dragY = interface->dragNow.y - interface->dragStart.y;
    *overlay = (RenderOverlay){
        .selection = interface->selection,
        .selectionCount = interface->selectionCount,
        .boxVisible =
            interface->dragging && dragX * dragX + dragY * dragY >= CLICK_DISTANCE * CLICK_DISTANCE,
        .boxCorner = interface->dragStart,
        .boxOtherCorner = interface->dragNow,
        .markerVisible = interface->markerVisible,
        .markerIsAttack = interface->markerIsAttack,
        .markerX = interface->markerX,
        .markerY = interface->markerY,
        .markerFade = interface->markerAge / MARKER_SECONDS,
    };
}
