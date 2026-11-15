/*
 * A shared library that exports a name outside the public interface, on
 * which the export check must fail.
 */
__attribute__((visibility("default"))) int phantomAllowedName(void) {
    return 1;
}

__attribute__((visibility("default"))) int leakedInternalName(void) {
    return 2;
}
