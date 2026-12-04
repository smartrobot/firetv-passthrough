# 3D Output

## Platform
Native Android TV application for the rooted Fire TV Cube 3.

## Purpose
Provide a standalone system-output control panel for HDMI frame packing and Void3D, independent of the player and Amazon's settings app.

## Stack
Android framework widgets and Java. No third-party runtime libraries or network permission. Magisk and the MVC kernel helper are required for device control.

## Current scope
Version 0.1 is a preview: save a requested output preference and check root/helper availability. It does not apply either mode. The kernel output selector and Void3D marker are unfinished. A saved preference must never be described as active output.

## Interaction
Use a TV remote. Show both output choices, an explicit save button, and a helper check. No selection is inferred when no preference has been saved.
