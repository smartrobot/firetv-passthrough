# 3D Output

## Platform
android

Native TV application for the rooted Fire TV Cube 3.

## Purpose
Provide a standalone system-output control panel for HDMI frame packing, Void3D, half-TAB, and half-SBS, independent of the player and Amazon's settings app.

## Stack
Android framework widgets and Java. No third-party runtime libraries or network permission. Magisk and the MVC kernel helper are required for device control.

## Current scope
Version 0.3 is experimental. It writes and reads back the kernel output selector, then saves the selection in the Fire TV AV module directory. The selection applies at the next MVC session. A saved selection is not evidence that a player has started 3D playback. The matching kernel helper and boot loader must be installed for restart persistence. Wholphin MVC playback has been exercised on the Cube. Display-side visual verification remains separate from helper status.

## Interaction
Use a TV remote. Show all four output choices, an explicit apply button, and a helper check. No selection is inferred when no preference has been saved.
