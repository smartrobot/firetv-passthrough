# 3D Output

## Platform
android

Native TV application for the rooted Fire TV Cube 3.

## Purpose
Provide a standalone system-output control panel for HDMI frame packing, Void3D, half-TAB, and half-SBS, independent of the player and Amazon's settings app.

## Stack
Android framework widgets and Java. No third-party runtime libraries or network permission. The Fire TV AV module's MVC kernel helper is required for device control; the app itself needs no root access.

## Current scope
Version 0.4 is experimental. It writes and reads back the helper's output selection through `/dev/mvc3dhw`, the same app interface players use; the module's root service saves the selection for the next boot. The selection applies at the next MVC session. A saved selection is not evidence that a player has started 3D playback. The matching kernel helper and boot loader must be installed for restart persistence. Wholphin MVC playback has been exercised on the Cube. Display-side visual verification remains separate from helper status.

## Interaction
Use a TV remote. Show all four output choices, an explicit apply button, and a helper check. No selection is inferred when no preference has been saved.
