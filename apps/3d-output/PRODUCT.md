# 3D Output

## Platform
Native Android TV application for the rooted Fire TV Cube 3.

## Purpose
Provide a standalone system-output control panel for HDMI frame packing and Void3D, independent of the player and Amazon's settings app.

## Stack
Android framework widgets and Java. No third-party runtime libraries or network permission. Magisk and the MVC kernel helper are required for device control.

## Current scope
Version 0.2 is experimental. It writes and reads back the kernel output selector, then saves the selection in the Fire TV AV module directory. The selection applies at the next MVC session. A saved selection is not evidence that a player has started 3D playback. The matching kernel helper and boot loader must be installed for restart persistence. End-to-end MVC movie playback is still under validation.

## Interaction
Use a TV remote. Show both output choices, an explicit apply button, and a helper check. No selection is inferred when no preference has been saved.
