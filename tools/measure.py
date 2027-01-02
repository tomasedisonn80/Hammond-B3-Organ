#!/usr/bin/env python3
"""Measure a WAV, or compare a hardware recording (first) with a model render."""

import sys

from calibration.compare import main

if __name__ == "__main__":
    sys.exit(main())
