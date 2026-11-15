#include "strategy/interface/interface.h"

#include "strategy/interface/missionPanel.h"
#include "strategy/interface/placement.h"

#include <math.h>
#include <stdio.h>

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

/* A notice shows for this many seconds and fades out in the last of them. */
static const float NOTICE_SECONDS = 2.5F;
static const float NOTICE_FADE_SECONDS = 0.5F;
static const float NOTICE_WIDTH = 260.0F;
static const float NOTICE_TOP = 12.0F;
static const float NOTICE_PADDING = 8.0F;
static const Color NOTICE_BACK = {14, 15, 18, 215};
static const Color NOTICE_TEXT = {240, 242, 246, 255};

/*
 * The scroll actions are bound to the directions in which they scroll, on
 * the screen, so the picture slides the same way in every view.
 */
typedef struct ScrollBinding {
    InterfaceAction action;
    float x;
    float y;
} ScrollBinding;

static const ScrollBinding SCROLL_BINDINGS[] = {
    {INTERFACE_ACTION_SCROLL_LEFT, -1.0F, 0.0F},
    {INTERFACE_ACTION_SCROLL_RIGHT, 1.0F, 0.0F},
    {INTERFACE_ACTION_SCROLL_UP, 0.0F, -1.0F},
    {INTERFACE_ACTION_SCROLL_DOWN, 0.0F, 1.0F},
};

/* Tells whether the key of the action is held. */
static bool actionHeld(const PlatformInput* input, const InterfaceView* view,
                       InterfaceAction action) {
    return input->keys[interfaceKey(view->keys, action)];
}

/* Tells whether the key of the action was pressed in this frame. */
static bool actionPressed(const PlatformInput* input, const InterfaceView* view,
                          InterfaceAction action) {
    return input->keysPressed[interfaceKey(view->keys, action)];
}

void interfaceCreate(Interface* interface, uint8_t localPlayer) {
    *interface = (Interface){.localPlayer = localPlayer};
}

const EntityView* interfaceFindEntity(const WorldSnapshot* snapshot, Handle entity) {
    uint32_t index = handleIndex(entity);
    uint32_t low = 0;
    uint32_t high = snapshot->entityCount;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (handleIndex(snapshot->entities[middle].entity) < index) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    if (low < snapshot->entityCount && handleEquals(snapshot->entities[low].entity, entity)) {
        return &snapshot->entities[low];
    }
    return NULL;
}

/* The mouse scrolls the view at the edges of the window, which the sidebar shares on the right. */
static void scroll(const PlatformInput* input, Camera* camera, const InterfaceView* view,
                   float seconds) {
    float directionX = 0.0F;
    float directionY = 0.0F;
    for (size_t index = 0; index < sizeof SCROLL_BINDINGS / sizeof SCROLL_BINDINGS[0]; index++) {
        if (actionHeld(input, view, SCROLL_BINDINGS[index].action)) {
            directionX += SCROLL_BINDINGS[index].x;
            directionY += SCROLL_BINDINGS[index].y;
        }
    }
    if (input->mouseInWindow) {
        directionX -= input->mouseX < SCROLL_EDGE ? 1.0F : 0.0F;
        directionX += input->mouseX > view->windowWidth - SCROLL_EDGE ? 1.0F : 0.0F;
        directionY -= input->mouseY < SCROLL_EDGE ? 1.0F : 0.0F;
        directionY += input->mouseY > view->windowHeight - SCROLL_EDGE ? 1.0F : 0.0F;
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

/* Picks the ground under a screen point, on the map's heights when the view has a map. */
static bool pickGround(const Camera* camera, const InterfaceView* view, ScreenPoint point, float* x,
                       float* y) {
    if (view->map == NULL) {
        return cameraPickGround(camera, point, x, y);
    }
    return cameraPickTerrain(camera, point, renderGroundHeight, view->map, x, y);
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
        pickGround(camera, view, point, &x, &y);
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
        const EntityDefinition* type = &view->definitions->entityTypes[entity->entityType];
        bool seen = entity->owner == player ||
                    visibilitySeesEntity(view->visibility, type, entity->position);
        if ((entity->owner == player) == owned && seen &&
            isUnderPoint(camera, view, entity, point)) {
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

static void addCue(Interface* interface, InterfaceCueKind kind, uint16_t entityType) {
    if (interface->cueCount < INTERFACE_MAX_CUES) {
        interface->cues[interface->cueCount++] = (InterfaceCue){(uint8_t)kind, entityType};
    }
}

/* A signal shows for this long, and keeps new ones near it away for this long. */
static const float SIGNAL_SHOW_SECONDS = 3.0F;
static const float SIGNAL_MEMORY_SECONDS = 10.0F;
/* An attack this close to a remembered signal raises none of its own. */
static const float SIGNAL_REACH = 12.0F;

/* Raises a signal at the place, unless a recent one lies near it. */
static void raiseSignal(Interface* interface, float x, float y) {
    for (uint32_t number = 0; number < interface->signalCount; number++) {
        float apartX = interface->signals[number].x - x;
        float apartY = interface->signals[number].y - y;
        if (apartX * apartX + apartY * apartY < SIGNAL_REACH * SIGNAL_REACH) {
            return;
        }
    }
    if (interface->signalCount == INTERFACE_MAX_SIGNALS) {
        return;
    }
    uint32_t number = interface->signalCount++;
    interface->signals[number] = (RenderSignal){x, y, 0.0F};
    interface->signalAges[number] = 0.0F;
    addCue(interface, INTERFACE_CUE_UNDER_ATTACK, 0);
    interfaceShowNotice(interface, "Under attack");
}

/*
 * Ages the signals and forgets the old ones, then, once per tick, raises a
 * signal where one of the local player's entities lost health since the
 * tick before.
 */
static void watchAttacks(Interface* interface, const WorldSnapshot* snapshot, float seconds) {
    uint32_t kept = 0;
    for (uint32_t number = 0; number < interface->signalCount; number++) {
        float age = interface->signalAges[number] + seconds;
        if (age < SIGNAL_MEMORY_SECONDS) {
            interface->signals[kept] = interface->signals[number];
            interface->signals[kept].fade = fminf(age / SIGNAL_SHOW_SECONDS, 1.0F);
            interface->signalAges[kept++] = age;
        }
    }
    interface->signalCount = kept;
    if (snapshot->tick == interface->healthTick) {
        return;
    }
    bool following = snapshot->tick == interface->healthTick + 1;
    interface->healthTick = snapshot->tick;
    for (uint32_t number = 0; number < snapshot->entityCount; number++) {
        const EntityView* view = &snapshot->entities[number];
        uint32_t slot = handleIndex(view->entity);
        bool known = handleEquals(interface->healthEntities[slot], view->entity);
        if (following && known && view->owner == interface->localPlayer &&
            view->health < interface->healths[slot]) {
            raiseSignal(interface, fixedToFloat(view->position.x), fixedToFloat(view->position.y));
        }
        interface->healthEntities[slot] = view->entity;
        interface->healths[slot] = view->health;
    }
}

/*
 * Lets the first selected unit answer with the cue, so a group answers
 * with one voice. A selection of buildings alone gives no answer.
 */
static void answerWith(Interface* interface, const InterfaceView* view, InterfaceCueKind kind) {
    for (uint32_t number = 0; number < interface->selectionCount; number++) {
        const EntityView* entity =
            interfaceFindEntity(view->snapshot, interface->selection[number]);
        if (entity != NULL &&
            (view->definitions->entityTypes[entity->entityType].components & COMPONENT_MOVEMENT)) {
            addCue(interface, kind, entity->entityType);
            return;
        }
    }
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

/*
 * Selects the player's units inside the box. Buildings are skipped when
 * units are inside; with the selection kept, it is the box's own units
 * that count, not the ones selected before.
 */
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
        bool found = false;
        for (uint32_t index = 0; index < view->snapshot->entityCount; index++) {
            const EntityView* entity = &view->snapshot->entities[index];
            const EntityDefinition* type = &view->definitions->entityTypes[entity->entityType];
            ScreenPoint centre = screenPosition(camera, entity);
            if (entity->owner == interface->localPlayer && (type->components & wanted) &&
                centre.x >= left && centre.x <= right && centre.y >= top && centre.y <= bottom) {
                addToSelection(interface, entity->entity);
                found = true;
            }
        }
        if (found) {
            return;
        }
    }
}

/* Gives a command the player, the tick and the next sequence number, and queues it. */
static void queueCommand(Interface* interface, const InterfaceView* view, Command command) {
    command.tick = view->snapshot->tick + 1;
    command.player = interface->localPlayer;
    command.sequence = interface->nextSequence++;
    commandQueuePush(view->queue, &command);
}

/* Tells whether the selected entity still exists and has all the required components. */
static bool hasComponents(const InterfaceView* view, Handle entity, uint32_t required,
                          uint32_t excluded) {
    const EntityView* found = interfaceFindEntity(view->snapshot, entity);
    if (found == NULL) {
        return false;
    }
    uint32_t components = view->definitions->entityTypes[found->entityType].components;
    return (components & required) == required && (components & excluded) == 0;
}

/*
 * Queues an order for the selected entities that have all the required
 * components and none of the excluded ones, split into commands of at most
 * COMMAND_MAX_ENTITIES. It returns false when no entity was ordered.
 */
static bool queueOrderFor(Interface* interface, const InterfaceView* view, Command order,
                          uint32_t required, uint32_t excluded) {
    order.entityCount = 0;
    bool ordered = false;
    for (uint32_t number = 0; number < interface->selectionCount; number++) {
        Handle entity = interface->selection[number];
        if (!hasComponents(view, entity, required, excluded)) {
            continue;
        }
        order.entities[order.entityCount++] = entity;
        if (order.entityCount == COMMAND_MAX_ENTITIES) {
            queueCommand(interface, view, order);
            order.entityCount = 0;
            ordered = true;
        }
    }
    if (order.entityCount > 0) {
        queueCommand(interface, view, order);
        ordered = true;
    }
    return ordered;
}

static void showMarker(Interface* interface, float x, float y, bool attack) {
    interface->markerVisible = true;
    interface->markerIsAttack = attack;
    interface->markerX = x;
    interface->markerY = y;
    interface->markerAge = 0.0F;
}

/* Tells whether the cell at the ground point holds resources now. */
static bool holdsResources(const InterfaceView* view, float x, float y) {
    const GameMap* map = view->map;
    uint32_t cell = (uint32_t)floorf(y) * map->width + (uint32_t)floorf(x);
    int32_t field = mapFieldOfCell(map, cell);
    return field >= 0 && (uint32_t)field < view->snapshot->resourceCount &&
           view->snapshot->resourceAmounts[field] > 0;
}

/*
 * Orders the selection to the ground point: harvesters harvest when it
 * holds resources, every other unit moves there with the flags, and
 * factories take it as their rally point. Holding Alt moves the units in
 * formation.
 */
static void orderToGround(Interface* interface, const PlatformInput* input,
                          const InterfaceView* view, float x, float y, uint16_t flags) {
    Fixed fixedX = (Fixed)lroundf(x * (float)FIXED_ONE);
    Fixed fixedY = (Fixed)lroundf(y * (float)FIXED_ONE);
    WorldPosition target = {fixedX, fixedY, 0};
    uint32_t notMoving = 0;
    if (flags == 0 && holdsResources(view, x, y)) {
        Command harvest = {
            .type = COMMAND_USE_ABILITY, .parameter = ABILITY_HARVEST, .targetPosition = target};
        queueOrderFor(interface, view, harvest, COMPONENT_HARVESTER, 0);
        notMoving = COMPONENT_HARVESTER;
    }
    if (actionHeld(input, view, INTERFACE_ACTION_FORMATION)) {
        flags |= COMMAND_FLAG_FORMATION;
    }
    Command move = {.type = COMMAND_MOVE, .flags = flags, .targetPosition = target};
    queueOrderFor(interface, view, move, COMPONENT_MOVEMENT, notMoving);
    Command rally = {.type = COMMAND_RALLY, .targetPosition = target};
    queueOrderFor(interface, view, rally, COMPONENT_FACTORY, 0);
    showMarker(interface, x, y, (flags & COMMAND_FLAG_ATTACK_MOVE) != 0);
}

/*
 * Orders the selection to the point: to attack the enemy under it, or to
 * the ground there, moving or, on an armed attack move, fighting the way.
 */
static void giveOrder(Interface* interface, const PlatformInput* input, const Camera* camera,
                      const InterfaceView* view, ScreenPoint point) {
    uint16_t flags = interface->attackMoveArmed ? COMMAND_FLAG_ATTACK_MOVE : 0;
    interface->attackMoveArmed = false;
    if (interface->selectionCount == 0 || view->queue == NULL) {
        return;
    }
    const EntityView* enemy = entityUnderPoint(camera, view, point, interface->localPlayer, false);
    if (enemy != NULL) {
        Command attack = {.type = COMMAND_ATTACK, .targetEntity = enemy->entity};
        queueOrderFor(interface, view, attack, 0, 0);
        answerWith(interface, view, INTERFACE_CUE_ATTACK);
        showMarker(interface, fixedToFloat(enemy->position.x), fixedToFloat(enemy->position.y),
                   true);
        return;
    }
    float x = 0.0F;
    float y = 0.0F;
    if (pickGround(camera, view, point, &x, &y)) {
        orderToGround(interface, input, view, x, y, flags);
        answerWith(interface, view, flags ? INTERFACE_CUE_ATTACK : INTERFACE_CUE_MOVE);
    }
}

static void startPlacing(Interface* interface, Handle factory, uint16_t entityType) {
    interface->placing = true;
    interface->placingFactory = factory;
    interface->placingType = entityType;
    interface->preview.visible = false;
}

/*
 * A left click on a button queues its type in the free factory, or starts
 * placing a finished building. A right click cancels the last order of the
 * type, and stops placing it.
 */
static void clickButton(Interface* interface, const InterfaceView* view, uint16_t entityType,
                        bool cancel) {
    ProductionStatus status = sidebarStatus(view, interface->localPlayer, entityType);
    bool building =
        (view->definitions->entityTypes[entityType].components & COMPONENT_BUILDING) != 0;
    if (cancel) {
        if (!handleIsNone(status.lastFactory)) {
            Command order = {.type = COMMAND_CANCEL, .parameter = entityType, .entityCount = 1};
            order.entities[0] = status.lastFactory;
            queueCommand(interface, view, order);
        }
        interface->placing = interface->placing && interface->placingType != entityType;
        return;
    }
    if (status.ready && building) {
        startPlacing(interface, status.readyFactory, entityType);
    } else if (status.available && !handleIsNone(status.freeFactory)) {
        Command order = {.type = COMMAND_PRODUCE, .parameter = entityType, .entityCount = 1};
        order.entities[0] = status.freeFactory;
        queueCommand(interface, view, order);
    } else {
        addCue(interface, INTERFACE_CUE_CANNOT, 0);
    }
}

static void clickSidebar(Interface* interface, const InterfaceView* view, SidebarHit hit,
                         bool right) {
    if (hit.target == SIDEBAR_TAB && !right) {
        sidebarOpenTab(&interface->sidebar, (uint8_t)hit.value);
        return;
    }
    if (view->queue == NULL) {
        return;
    }
    if (hit.target == SIDEBAR_BUTTON) {
        clickButton(interface, view, (uint16_t)hit.value, right);
    } else if (hit.target == SIDEBAR_SELL && !right) {
        queueOrderFor(interface, view, (Command){.type = COMMAND_SELL}, COMPONENT_BUILDING, 0);
    } else if (hit.target == SIDEBAR_REPAIR && !right) {
        queueOrderFor(interface, view, (Command){.type = COMMAND_REPAIR}, COMPONENT_BUILDING, 0);
    } else if (hit.target == SIDEBAR_PRIMARY && !right) {
        queueOrderFor(interface, view, (Command){.type = COMMAND_PRIMARY}, COMPONENT_FACTORY, 0);
    }
}

/* Tells whether the factory still holds the finished building of the type at its head. */
static bool buildingWaits(const InterfaceView* view, Handle factory, uint16_t entityType) {
    const WorldSnapshot* snapshot = view->snapshot;
    for (uint32_t number = 0; number < snapshot->factoryCount; number++) {
        const FactoryView* found = &snapshot->factories[number];
        if (handleEquals(found->entity, factory)) {
            return found->queueCount > 0 && found->ready && found->queue[0] == entityType;
        }
    }
    return false;
}

/*
 * While placing, the footprint follows the mouse over the map. A left
 * click there places the building where the preview shows it fitting,
 * and a right click or Escape stops placing.
 */
static void place(Interface* interface, const PlatformInput* input, const Camera* camera,
                  const InterfaceView* view, bool overMap) {
    interface->preview.visible = false;
    if (!buildingWaits(view, interface->placingFactory, interface->placingType) ||
        input->keys[PLATFORM_KEY_ESCAPE] || (overMap && input->rightPressed) ||
        view->queue == NULL) {
        interface->placing = false;
        return;
    }
    float x = 0.0F;
    float y = 0.0F;
    if (!overMap ||
        !pickGround(camera, view, (ScreenPoint){input->mouseX, input->mouseY}, &x, &y)) {
        return;
    }
    const EntityDefinition* type = &view->definitions->entityTypes[interface->placingType];
    int32_t cornerX = 0;
    int32_t cornerY = 0;
    placementCorner(type, x, y, &cornerX, &cornerY);
    placementPreview(view, interface->localPlayer, interface->placingType, cornerX, cornerY,
                     &interface->preview);
    if (input->leftPressed && !placementFits(&interface->preview)) {
        addCue(interface, INTERFACE_CUE_CANNOT, 0);
    }
    if (input->leftPressed && placementFits(&interface->preview)) {
        Command order = {.type = COMMAND_PLACE, .parameter = interface->placingType};
        order.targetPosition = (WorldPosition){
            fixedFromInt(cornerX) + fixedFromRatio(type->building.width, 2),
            fixedFromInt(cornerY) + fixedFromRatio(type->building.height, 2),
            0,
        };
        order.entityCount = 1;
        order.entities[0] = interface->placingFactory;
        queueCommand(interface, view, order);
        interface->placing = false;
        interface->preview.visible = false;
    }
}

/* Selects with clicks and boxes on the map, and gives orders with the right button. */
static void handleMap(Interface* interface, const PlatformInput* input, const Camera* camera,
                      const InterfaceView* view, bool overMap) {
    ScreenPoint mouse = {input->mouseX, input->mouseY};
    bool adding = actionHeld(input, view, INTERFACE_ACTION_ADD_TO_SELECTION);
    if (interface->attackMoveArmed && overMap && input->leftPressed) {
        giveOrder(interface, input, camera, view, mouse);
        return;
    }
    if (input->leftPressed && overMap) {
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
        answerWith(interface, view, INTERFACE_CUE_SELECT);
    }
    if (input->rightPressed && overMap) {
        interface->attackMoveArmed = false;
        giveOrder(interface, input, camera, view, mouse);
    }
}

/*
 * Answers the minimap: the left button, pressed there and held while the
 * mouse moves, puts the place under the mouse in the middle of the view,
 * and the right button orders the selection to the place. A dark minimap,
 * whose player lacks its provider, takes nothing. It returns true when the
 * minimap took the mouse.
 */
static bool useMinimap(Interface* interface, const PlatformInput* input, Camera* camera,
                       const InterfaceView* view, SidebarHit hit) {
    if (!input->leftDown) {
        interface->minimapDragging = false;
    }
    bool onMinimap =
        hit.target == SIDEBAR_MINIMAP && view->snapshot->minimapAvailable[interface->localPlayer];
    bool armedClick = onMinimap && input->leftPressed && interface->attackMoveArmed;
    if (onMinimap && input->leftPressed && !armedClick) {
        interface->minimapDragging = true;
    }
    bool ordering = onMinimap && (input->rightPressed || armedClick);
    if (!interface->minimapDragging && !ordering) {
        return false;
    }
    float x = 0.0F;
    float y = 0.0F;
    sidebarMinimapPlace(&interface->sidebar, view->map->width, view->map->height, input->mouseX,
                        input->mouseY, &x, &y);
    x = fminf(fmaxf(x, 0.0F), (float)view->map->width);
    y = fminf(fmaxf(y, 0.0F), (float)view->map->height);
    if (interface->minimapDragging) {
        cameraCentreOn(camera, x, y);
    }
    uint16_t flags = armedClick ? COMMAND_FLAG_ATTACK_MOVE : 0;
    if (ordering) {
        interface->attackMoveArmed = false;
    }
    if (ordering && interface->selectionCount > 0 && view->queue != NULL) {
        orderToGround(interface, input, view, x, y, flags);
        answerWith(interface, view, flags ? INTERFACE_CUE_ATTACK : INTERFACE_CUE_MOVE);
    }
    return true;
}

/*
 * Lets the wheel scroll the sidebar's buttons while the mouse lies over
 * them, and marks the tooltip of the part under the mouse.
 */
static void hoverSidebar(Interface* interface, const PlatformInput* input,
                         const InterfaceView* view, SidebarHit hit) {
    PanelBox area = interface->sidebar.buttonArea;
    bool overButtons = input->mouseX >= area.left && input->mouseX < area.left + area.width &&
                       input->mouseY >= area.top && input->mouseY < area.top + area.height;
    if (overButtons && input->wheel != 0.0F) {
        sidebarScroll(&interface->sidebar, input->wheel > 0.0F ? -1 : 1);
    }
    char text[TOOLTIP_TEXT_CAPACITY];
    if (input->mouseInWindow &&
        sidebarTooltip(&interface->sidebar, view, interface->localPlayer, hit, text, sizeof text)) {
        /* The key tells the part and its value apart, so moving between buttons starts anew. */
        uint32_t key = ((uint32_t)hit.target << 16) | (hit.value & 0xFFFFU);
        tooltipHover(&interface->tooltip, key, text);
    }
}

static void handleMouse(Interface* interface, const PlatformInput* input, Camera* camera,
                        const InterfaceView* view) {
    SidebarHit hit = sidebarHitTest(&interface->sidebar, input->mouseX, input->mouseY);
    hoverSidebar(interface, input, view, hit);
    if (!interface->placing && useMinimap(interface, input, camera, view, hit)) {
        return;
    }
    bool overMap = hit.target == SIDEBAR_OUTSIDE;
    if (!overMap && (input->leftPressed || input->rightPressed)) {
        addCue(interface, INTERFACE_CUE_CLICK, 0);
        clickSidebar(interface, view, hit, input->rightPressed);
    }
    if (interface->placing) {
        place(interface, input, camera, view, overMap);
        return;
    }
    handleMap(interface, input, camera, view, overMap);
}

/*
 * The attack move key arms an attack move while units of the selection can
 * move; Escape, or a selection without them, disarms it.
 */
static void armAttackMove(Interface* interface, const PlatformInput* input,
                          const InterfaceView* view) {
    bool canMove = false;
    for (uint32_t number = 0; number < interface->selectionCount && !canMove; number++) {
        canMove = hasComponents(view, interface->selection[number], COMPONENT_MOVEMENT, 0);
    }
    if (actionPressed(input, view, INTERFACE_ACTION_ATTACK_MOVE) && canMove &&
        !interface->placing) {
        interface->attackMoveArmed = true;
    }
    if (input->keysPressed[PLATFORM_KEY_ESCAPE] || !canMove) {
        interface->attackMoveArmed = false;
    }
}

void interfaceShowNotice(Interface* interface, const char* text) {
    snprintf(interface->notice, sizeof interface->notice, "%s", text);
    interface->noticeAge = 0.0F;
}

/* Describes the notice in a band at the top of the map area, fading out at its end. */
static void describeNotice(Interface* interface, const InterfaceView* view, float mapWidth) {
    if (interface->notice[0] == '\0' || interface->noticeAge >= NOTICE_SECONDS ||
        view->fonts == NULL) {
        return;
    }
    float left = NOTICE_SECONDS - interface->noticeAge;
    float fade = left < NOTICE_FADE_SECONDS ? left / NOTICE_FADE_SECONDS : 1.0F;
    uint32_t size = fontsSize(view->fonts, FONT_ROLE_TEXT);
    float height = panelLineHeight(view->fonts, FONT_ROLE_TEXT, size) + 2.0F * NOTICE_PADDING;
    PanelBox band = panelBox((mapWidth - NOTICE_WIDTH) / 2.0F, NOTICE_TOP, NOTICE_WIDTH, height);
    Color back = NOTICE_BACK;
    back.alpha = (uint8_t)((float)back.alpha * fade);
    Color text = NOTICE_TEXT;
    text.alpha = (uint8_t)((float)text.alpha * fade);
    panelAddBox(&interface->panel, band, back);
    panelAddCentredText(&interface->panel, view->fonts, FONT_ROLE_TEXT, size, interface->notice,
                        band, text);
}

/*
 * Describes everything that the interface draws over the map: the
 * mission's objectives, messages and outcome and the latest notice over
 * the map area, and the sidebar on the right.
 */
static void describePanel(Interface* interface, const InterfaceView* view) {
    panelClear(&interface->panel);
    float mapWidth = view->windowWidth - SIDEBAR_WIDTH;
    missionPanelDescribe(view, interface->localPlayer, mapWidth, &interface->panel);
    if (view->panelVideo != NULL) {
        videoPanelDescribeCorner(&interface->panel, view->fonts, mapWidth, view->panelVideo);
    }
    describeNotice(interface, view, mapWidth);
    sidebarDescribe(&interface->sidebar, view, interface->localPlayer, &interface->panel);
    tooltipDescribe(&interface->tooltip, &interface->panel, view->fonts, interface->mouseX,
                    interface->mouseY, view->windowWidth, view->windowHeight);
}

/*
 * Opens the sidebar's other tab on its key, and clicks the button of a
 * type whose hotkey was pressed, wherever its button is, unless one of the
 * interface's actions has that key.
 */
static void useSidebarKeys(Interface* interface, const PlatformInput* input,
                           const InterfaceView* view) {
    if (actionPressed(input, view, INTERFACE_ACTION_NEXT_TAB)) {
        sidebarOpenTab(&interface->sidebar,
                       (uint8_t)((interface->sidebar.tab + 1) % SIDEBAR_TAB_COUNT));
    }
    if (view->queue == NULL || interface->placing) {
        return;
    }
    for (uint32_t type = 0; type < view->definitions->entityTypeCount; type++) {
        const EntityDefinition* definition = &view->definitions->entityTypes[type];
        int32_t key = definition->hotkey[0] != '\0' ? platformKeyNamed(definition->hotkey) : -1;
        if (key < 0 || !input->keysPressed[key] ||
            interfaceKeyIsBound(view->keys, (PlatformKey)key) || !definition->buildable ||
            definition->build.producers == 0) {
            continue;
        }
        addCue(interface, INTERFACE_CUE_CLICK, 0);
        clickButton(interface, view, (uint16_t)type, false);
    }
}

/* Shows the cut-scene alone and notes what the player asks of it. */
static void playCutscene(Interface* interface, const PlatformInput* input,
                         const InterfaceView* view) {
    VideoKeys keys = {
        .skip = interfaceKey(view->keys, INTERFACE_ACTION_SKIP),
        .back = interfaceKey(view->keys, INTERFACE_ACTION_SCROLL_LEFT),
        .forward = interfaceKey(view->keys, INTERFACE_ACTION_SCROLL_RIGHT),
    };
    videoControlsRead(&interface->cutsceneControls, input, keys);
    interface->dragging = false;
    panelClear(&interface->panel);
    videoPanelDescribeCutscene(&interface->panel, view->fonts, view->windowWidth,
                               view->windowHeight, view->cutscene);
}

void interfaceUpdate(Interface* interface, const PlatformInput* input, Camera* camera,
                     const InterfaceView* view, float seconds) {
    sidebarLayout(&interface->sidebar, view->definitions, view->map->width, view->map->height,
                  view->windowWidth, view->windowHeight);
    interface->cueCount = 0;
    if (view->cutscene != NULL) {
        playCutscene(interface, input, view);
        return;
    }
    scroll(input, camera, view, seconds);
    forgetTheDead(interface, view->snapshot);
    watchAttacks(interface, view->snapshot, seconds);
    armAttackMove(interface, input, view);
    tooltipBegin(&interface->tooltip, seconds);
    interface->mouseX = input->mouseX;
    interface->mouseY = input->mouseY;
    handleMouse(interface, input, camera, view);
    useSidebarKeys(interface, input, view);
    tooltipEnd(&interface->tooltip);
    interface->markerAge += seconds;
    if (interface->markerAge >= MARKER_SECONDS) {
        interface->markerVisible = false;
    }
    interface->noticeAge += seconds;
    interface->quickSaveAsked |= actionPressed(input, view, INTERFACE_ACTION_QUICK_SAVE);
    interface->quickLoadAsked |= actionPressed(input, view, INTERFACE_ACTION_QUICK_LOAD);
    describePanel(interface, view);
}

void interfaceDescribe(Interface* interface, const InterfaceView* view) {
    sidebarLayout(&interface->sidebar, view->definitions, view->map->width, view->map->height,
                  view->windowWidth, view->windowHeight);
    describePanel(interface, view);
}

void interfacePanel(const Interface* interface, RenderPanel* panel) {
    *panel = (RenderPanel){interface->panel.items, interface->panel.count};
}

void interfaceOverlay(const Interface* interface, RenderOverlay* overlay) {
    float dragX = interface->dragNow.x - interface->dragStart.x;
    float dragY = interface->dragNow.y - interface->dragStart.y;
    *overlay = (RenderOverlay){
        .localPlayer = interface->localPlayer,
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
        .placement = interface->preview,
        .signals = interface->signals,
        .signalCount = interface->signalCount,
    };
    overlay->placement.visible = interface->placing && interface->preview.visible;
}
