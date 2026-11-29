-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: AGPL-3.0-only

on run
    launchApplication({})
end run

on open droppedFiles
    launchApplication(droppedFiles)
end open

on launchApplication(itemsToOpen)
    set shortcutPath to POSIX path of (path to me)
    set packageDirectory to do shell script "/usr/bin/dirname " & quoted form of shortcutPath
    set mainBundle to packageDirectory & "/WingHexExplorer2.app"
    set launchCommand to "/usr/bin/open -n -a " & quoted form of mainBundle & " --args @MODE@"
    if (count of itemsToOpen) is greater than 0 then
        set launchCommand to launchCommand & " --"
        repeat with itemToOpen in itemsToOpen
            set launchCommand to launchCommand & " " & quoted form of (POSIX path of (contents of itemToOpen))
        end repeat
    end if
    do shell script launchCommand
end launchApplication
