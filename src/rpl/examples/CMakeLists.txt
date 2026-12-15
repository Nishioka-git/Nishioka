build_lib_example(
  NAME scenario
  SOURCE_FILES scenario.cc
  LIBRARIES_TO_LINK
    ${libnetwork}
    ${libsixlowpan}
    ${libinternet}
    ${liblr-wpan}
    ${librpl}
)

build_lib_example(
  NAME scenario-two-dodag
  SOURCE_FILES scenario-two-dodag.cc
  LIBRARIES_TO_LINK
    ${libnetwork}
    ${libsixlowpan}
    ${libinternet}
    ${liblr-wpan}
    ${librpl}
)
