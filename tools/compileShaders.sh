#!/bin/sh
# Translates every HLSL shader in shaders/ into SPIR-V, Metal Shading
# Language and DXIL with SDL_shadercross, as docs/decisions/shaders.md
# decides, and writes the hash manifest that the shaderCheck test reads.
#
# Usage: tools/compileShaders.sh
#
# Each shader file holds the entry points vertexMain and fragmentMain. The
# file shaders/name.hlsl becomes shaders/compiled/nameVertex.spv,
# nameVertex.msl and nameVertex.dxil, and the same three files for
# nameFragment. The outputs and shaders/compiled/manifest.txt are
# committed together with the change to the shader.
#
# The script needs the shadercross program. It looks for it in
# SHADERCROSS, then in ~/Developer/tools/sdlshadercross/current/bin, then
# on the PATH. tools/README.md describes how it was obtained.
set -eu

root="$(cd "$(dirname "$0")/.." && pwd)"
compiler="${SHADERCROSS:-$HOME/Developer/tools/sdlshadercross/current/bin/shadercross}"
if [ ! -x "$compiler" ]; then
    compiler="$(command -v shadercross || true)"
fi
if [ -z "$compiler" ]; then
    echo "compileShaders: shadercross was not found; see tools/README.md" >&2
    exit 1
fi

cd "$root"
mkdir -p shaders/compiled

# translate <source> <stage> <entry point> <output name>
translate() {
    for format in SPIRV:spv MSL:msl DXIL:dxil; do
        destination="${format%%:*}"
        extension="${format##*:}"
        "$compiler" "$1" --source HLSL --dest "$destination" --stage "$2" \
            --entrypoint "$3" --output "shaders/compiled/$4.$extension"
    done
}

for source in shaders/*.hlsl; do
    name="$(basename "$source" .hlsl)"
    translate "$source" vertex vertexMain "${name}Vertex"
    translate "$source" fragment fragmentMain "${name}Fragment"
done

# The manifest lists the SHA-256 of every source and every output, so the
# shaderCheck test notices a source that changed without a new translation.
{
    shasum -a 256 shaders/*.hlsl
    shasum -a 256 shaders/compiled/*.spv shaders/compiled/*.msl shaders/compiled/*.dxil
} > shaders/compiled/manifest.txt
echo "compileShaders: translated $(ls shaders/*.hlsl | wc -l | tr -d ' ') shaders"
