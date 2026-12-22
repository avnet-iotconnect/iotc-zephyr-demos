# Training assets

The dataset behind the shipped [`../model/`](../model/), so you can reproduce
the training, or skip the capture step and go straight to eIQ Time Series
Studio. The step-by-step walkthrough is in [`../TRAINING.md`](../TRAINING.md).

| File | What |
|---|---|
| `capture-session.csv` | raw console capture from the capture firmware (10 755 samples, `VIB,t_ms,state,ax_g,ay_g,az_g`, about 70 samples per second, FXLS8974 at 400 Hz ODR), board resting at about 53° |
| `capture-session-2.csv` | the same capture on a second board and Click (13 299 samples), resting at about 43° |
| `capture-session-3.csv` | the second board, lying flat (13 334 samples) |
| `capture-session-4.csv` | the second board, lying flat, after the motors had been running for more than an hour (29 085 samples) |
| `tss/{idle,balanced,unbalanced,both}.csv` | the four captures converted per class by [`../tools/tss_convert.py`](../tools/tss_convert.py): one row per 1 s window, space-delimited `level kurtosis median_ratio`, ready for TSS import (delimiter = Space, channels = 3) |

The four classes come from the ML Vibro Sens Click's own motors, driven by the
capture firmware: `idle` (motors off), `balanced` (healthy baseline motor),
`unbalanced` (fault motor), `both` (both motors).

The captures differ on purpose. The same motor shakes one board harder than
another, and shakes the same board harder once it has warmed up, so the
training data covers two boards, three resting positions, and cold and warm
motors.
