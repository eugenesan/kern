# ESP-IDF component metadata.  The host simulator links these sources
# directly through simulator/CMakeLists.txt.
# Fork-only component (upstream declined NFC); the dispatcher only --
# backends are linked by the platform builds (BCM2079x/Nexus, PC/SC/sim).
set(nfc_srcs "nfc.c")

idf_component_register(SRCS ${nfc_srcs}
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES "")
