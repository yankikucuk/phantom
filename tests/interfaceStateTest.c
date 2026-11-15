/*
 * Saves the interface's section and restores it: the local player, the
 * number of the next command, the camera's centre and the selection come
 * back, while placing a building does not. Sections of an unknown version,
 * with a centre off the map or with bytes missing or left over are refused
 * and change nothing.
 */

#include "check.h"
#include "strategy/interface/interface.h"

#include <math.h>
#include <string.h>

static Camera makeCamera(void) {
    ViewDefinition view = {.projection = VIEW_FRONT, .pitchDegrees = 45, .pixelsPerCell = 32};
    Camera camera;
    cameraCreate(&camera, &view, 48.0F, 32.0F);
    cameraSetViewSize(&camera, 400.0F, 300.0F);
    return camera;
}

static void testRoundTrip(void) {
    Interface saved;
    interfaceCreate(&saved, 1);
    saved.nextSequence = 77;
    saved.selectionCount = 3;
    saved.selection[0] = handleMake(4, 1);
    saved.selection[1] = handleMake(9, 2);
    saved.selection[2] = handleMake(4095, 7);
    saved.placing = true;
    Camera camera = makeCamera();
    camera.centreX = 20.5F;
    camera.centreY = 11.25F;
    ByteWriter writer = {0};
    interfaceSave(&saved, &camera, &writer);
    CHECK(!writer.failed);

    Interface restored;
    interfaceCreate(&restored, 0);
    Camera restoredCamera = makeCamera();
    CHECK(interfaceRestore(&restored, &restoredCamera, INTERFACE_STATE_VERSION, writer.bytes,
                           writer.size));
    CHECK(restored.localPlayer == 1 && restored.nextSequence == 77);
    CHECK(restored.selectionCount == 3 && !restored.placing);
    CHECK(memcmp(restored.selection, saved.selection, 3 * sizeof(Handle)) == 0);
    CHECK(restoredCamera.centreX == 20.5F && restoredCamera.centreY == 11.25F);
    byteWriterRelease(&writer);
}

static void expectRefusal(uint32_t version, const uint8_t* bytes, size_t size) {
    Interface interface;
    interfaceCreate(&interface, 0);
    interface.nextSequence = 5;
    Camera camera = makeCamera();
    float centreX = camera.centreX;
    CHECK(!interfaceRestore(&interface, &camera, version, bytes, size));
    CHECK(interface.nextSequence == 5 && camera.centreX == centreX);
}

static void testRefusals(void) {
    Interface interface;
    interfaceCreate(&interface, 0);
    interface.selectionCount = 2;
    Camera camera = makeCamera();
    ByteWriter writer = {0};
    interfaceSave(&interface, &camera, &writer);
    expectRefusal(INTERFACE_STATE_VERSION + 1, writer.bytes, writer.size);
    for (size_t size = 0; size < writer.size; size++) {
        expectRefusal(INTERFACE_STATE_VERSION, writer.bytes, size);
    }
    byteWriteNumber(&writer, 0, 1);
    expectRefusal(INTERFACE_STATE_VERSION, writer.bytes, writer.size);
    byteWriterRelease(&writer);

    camera.centreX = 1000.0F;
    interfaceSave(&interface, &camera, &writer);
    expectRefusal(INTERFACE_STATE_VERSION, writer.bytes, writer.size);
    byteWriterRelease(&writer);
    camera.centreX = NAN;
    interfaceSave(&interface, &camera, &writer);
    expectRefusal(INTERFACE_STATE_VERSION, writer.bytes, writer.size);
    byteWriterRelease(&writer);
}

int main(void) {
    testRoundTrip();
    testRefusals();
    return EXIT_SUCCESS;
}
