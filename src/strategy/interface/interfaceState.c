#include "strategy/interface/interface.h"

#include <string.h>

/*
 * The interface section of a saved game. All numbers are little-endian, and
 * the camera's centre is written as the bits of its 32-bit floating-point
 * numbers, which are the same on every machine the engine runs on.
 *
 *   player     the local player (u8) and the sequence number of its next
 *              command (u32)
 *   camera     the world point in the middle of the view, x and y
 *   selection  the number of selected entities (u32) and their handles
 */

static uint32_t bitsOfFloat(float value) {
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof bits);
    return bits;
}

static float floatOfBits(uint32_t bits) {
    float value = 0.0F;
    memcpy(&value, &bits, sizeof value);
    return value;
}

void interfaceSave(const Interface* interface, const Camera* camera, ByteWriter* writer) {
    byteWriteNumber(writer, interface->localPlayer, 1);
    byteWriteNumber(writer, interface->nextSequence, 4);
    byteWriteNumber(writer, bitsOfFloat(camera->centreX), 4);
    byteWriteNumber(writer, bitsOfFloat(camera->centreY), 4);
    byteWriteNumber(writer, interface->selectionCount, 4);
    for (uint32_t number = 0; number < interface->selectionCount; number++) {
        byteWriteNumber(writer, interface->selection[number].value, 4);
    }
}

/*
 * The restored selection may name entities that the interface no longer
 * finds, which it forgets on its next update, as it does with the dead.
 */
bool interfaceRestore(Interface* interface, Camera* camera, uint32_t version, const uint8_t* bytes,
                      size_t size) {
    ByteReader reader = byteReaderOf(bytes, size);
    uint8_t localPlayer = (uint8_t)byteReadNumber(&reader, 1);
    uint32_t nextSequence = (uint32_t)byteReadNumber(&reader, 4);
    float centreX = floatOfBits((uint32_t)byteReadNumber(&reader, 4));
    float centreY = floatOfBits((uint32_t)byteReadNumber(&reader, 4));
    uint64_t selectionCount = byteReadNumber(&reader, 4);
    bool centreFits = centreX >= 0.0F && centreX <= camera->mapWidth && centreY >= 0.0F &&
                      centreY <= camera->mapHeight;
    if (version != INTERFACE_STATE_VERSION || reader.broken || !centreFits ||
        localPlayer >= WORLD_MAX_PLAYERS || selectionCount > INTERFACE_MAX_SELECTION ||
        byteReaderRemaining(&reader) != 4 * selectionCount) {
        return false;
    }
    interfaceCreate(interface, localPlayer);
    interface->nextSequence = nextSequence;
    interface->selectionCount = (uint32_t)selectionCount;
    for (uint32_t number = 0; number < interface->selectionCount; number++) {
        interface->selection[number] = (Handle){(uint32_t)byteReadNumber(&reader, 4)};
    }
    camera->centreX = centreX;
    camera->centreY = centreY;
    cameraSetViewSize(camera, camera->viewWidth, camera->viewHeight);
    return true;
}
