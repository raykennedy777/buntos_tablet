# Not tested on this tablet

- Sound: headset. The four speakers and the microphone work (2026-12-23): the microphone heard
  700 Hz and 2100 Hz from each speaker alone, 26 to 44 dB above the noise before the tone. The lower
  right one was the weakest there, 7 to 18 dB below the others; nobody has judged that by ear
- Bluetooth keyboard and mouse. Headphones pair and play sound (the user, 2026-12-23), with the codec SBC. The user had to select them as the
  output by hand the first time. WirePlumber now stores that choice; not checked at a second connection
- Writing with the pen in an app, and its button. The pen moves the pointer (the user, 2026-12-23, patch 0019). The kernel reports it (2026-12-23, screen at 120 Hz): 1537
  reports with position, hover, 15 tip contacts, pressure 0 to 4095, and tilt from -43 to 47 degrees.
  The user pressed its button near the screen: the touch driver reported nothing. The pen also shows up
  over Bluetooth as `Lenovo Tab Pen Plus`, not paired, so the button possibly reports there. Next: pair
  it and look for a new input device
- Rear camera. The front camera and face unlock work (2026-12-23): `sudo` accepted the face of the user.
  Not tested: the lock screen, and a photo of the face
- Any real sleep and resume, also with the fingerprint services active
- Unlock of the lock screen with a finger
- `buntos-bootconf init` (automatic fallback to an older system)
- Release start-up image. The tablet runs the `dev` image, which gives a root
  shell over USB with no password.
