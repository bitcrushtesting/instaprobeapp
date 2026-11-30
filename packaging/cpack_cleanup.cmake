# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# CPACK_POST_BUILD_SCRIPTS: remove CPack's staging tree after packaging.
# On macOS it contains a symlink to /Applications; left in the build tree,
# Qt's configure-time QML import scan (rooted at the source directory) would
# walk into every installed app and bundle QML modules we never use.
if(CPACK_TEMPORARY_DIRECTORY AND IS_DIRECTORY "${CPACK_TEMPORARY_DIRECTORY}")
    file(REMOVE_RECURSE "${CPACK_TEMPORARY_DIRECTORY}")
endif()
