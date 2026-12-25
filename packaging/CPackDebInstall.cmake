# This file is executed during cpack time.
# The command is
# cpack -G DEB

find_program(CPACK_DEBIAN_DEBHELPER dh_prep)
if(NOT CPACK_DEBIAN_DEBHELPER)
  message(FATAL_ERROR "debhelper not found, required for cpack -G DEB")
endif()

find_program(CPACK_DEBIAN_MARKDOWN markdown)
if(NOT CPACK_DEBIAN_MARKDOWN)
  message(FATAL_ERROR "markdown not found, required for cpack -G DEB")
endif()

find_program(CPACK_DEBIAN_DEBCHANGE debchange)
if(NOT CPACK_DEBIAN_DEBCHANGE)
  message(FATAL_ERROR "debchange not found, required for cpack -G DEB")
endif()

# We create a temporary debian folder that the debhelper below run as usual.
# The final debian folder is created independently by cpack
message(NOTICE "Creating temporary debian folder for debhelper")
file(
  COPY ${CPACK_DEBIAN_SOURCE_DIR}/packaging/debian
  DESTINATION ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}
)
set(CPACK_DEBIAN_PACKAGE_BUILD_DEPENDS_EXTRA "libavformat-dev, ")
configure_file(
  ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian/control.in
  ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian/control
  @ONLY
)
file(
  REMOVE
  ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian/control.in
)

file(
  COPY ${CPACK_DEBIAN_SOURCE_DIR}/res/linux/mixxx-usb-uaccess.rules
  DESTINATION ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian
)
file(
  RENAME
  ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian/mixxx-usb-uaccess.rules
  ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian/uborosdj.uborosdj-usb-uaccess.udev
)

execute_process(
  COMMAND ${CPACK_DEBIAN_MARKDOWN} ${CPACK_DEBIAN_SOURCE_DIR}/CHANGELOG.md
  OUTPUT_FILE NEWS.html
  WORKING_DIRECTORY
    ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian
)

if(DEB_BUILD)
  execute_process(
    COMMAND lsb_release --short --codename
    OUTPUT_VARIABLE BUILD_MACHINE_RELEASE
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
endif()

# -b: the changelog goes on from the one of Mixxx, that has higher versions
execute_process(
  COMMAND
    ${CPACK_DEBIAN_DEBCHANGE} -b --package ${CPACK_DEBIAN_PACKAGE_NAME} -v
    "${CPACK_DEBIAN_PACKAGE_VERSION}-${CPACK_DEBIAN_PACKAGE_RELEASE}" -M
    "Build of ${CPACK_DEBIAN_PACKAGE_VERSION}"
  WORKING_DIRECTORY ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}
)
execute_process(
  COMMAND
    ${CPACK_DEBIAN_DEBCHANGE} -r -M "Build of ${CPACK_DEBIAN_PACKAGE_VERSION}"
  WORKING_DIRECTORY ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}
)

function(run_dh dh_command)
  execute_process(
    COMMAND ${dh_command} ${ARGV1} ${ARGV2} -P.
    WORKING_DIRECTORY ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}
    RESULT_VARIABLE CPACK_DEBIAN_DH_RET
  )
  if(NOT CPACK_DEBIAN_DH_RET EQUAL "0")
    message(
      FATAL_ERROR
      "${dh_command} returned exit code ${CPACK_DEBIAN_DH_RET}"
    )
  endif()
endfunction()

# We don't need root, normally read as Rules-Requires-Root from debian/control
set(ENV{DEB_RULES_REQUIRES_ROOT} no)

run_dh(dh_testdir)
run_dh(dh_testroot)
run_dh(dh_installdocs)
run_dh(dh_installchangelogs)
run_dh(dh_installudev --name=uborosdj-usb-uaccess --priority=69)

# Remove temporary files only needed by debhelpers
file(
  REMOVE_RECURSE
  ${CPACK_TOPLEVEL_DIRECTORY}/${CPACK_PACKAGE_FILE_NAME}/debian
)
