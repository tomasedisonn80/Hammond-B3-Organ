"""A turning part as a shutter sees it while it turns through one whole step.

The frames stand still at even steps. What lies between two of them is filled in
by following every pixel from one to the next, and the light of it is averaged.
Needs OpenCV (opencv-python-headless).
"""
import cv2
import numpy as np

SAMPLES = 24  # Pictures averaged for one step.


def swept(stack):
    """Frame i smeared over [i - 1/2, i + 1/2); the last one runs on into the first."""
    n, h, w = stack.shape[:3]
    flow = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_MEDIUM)
    flow.setFinestScale(0)
    flow.setPatchSize(8)
    flow.setPatchStride(3)
    clahe = cv2.createCLAHE(3.0, (4, 4))
    grey = [clahe.apply(cv2.cvtColor(f, cv2.COLOR_RGB2GRAY)) for f in stack]
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    light = np.zeros(stack.shape, np.float32)
    for i in range(n):
        k = (i + 1) % n
        there, back = flow.calc(grey[i], grey[k], None), flow.calc(grey[k], grey[i], None)
        # What stands still must not be dragged along.
        moving = (np.abs(stack[i].astype(np.int16) - stack[k]).max(-1) > 4).astype(np.uint8)
        moving = cv2.GaussianBlur(cv2.dilate(moving, np.ones((7, 7), np.uint8)).astype(np.float32), (0, 0), 2.0)[..., None]
        there, back = there * moving, back * moving
        a, b = stack[i].astype(np.float32) ** 2, stack[k].astype(np.float32) ** 2
        for s in range(SAMPLES):
            t = (s + 0.5) / SAMPLES
            early = cv2.remap(a, xx - t * there[..., 0], yy - t * there[..., 1], cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
            late = cv2.remap(b, xx - (1 - t) * back[..., 0], yy - (1 - t) * back[..., 1], cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
            light[i if t < 0.5 else k] += (1 - t) * early + t * late
    return np.clip(np.sqrt(light / SAMPLES) + 0.5, 0, 255).astype(np.uint8)
