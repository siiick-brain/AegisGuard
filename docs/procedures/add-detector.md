# Add a detector

1. Describe the input, expected signal and enforcement decision.
2. Add positive and benign examples. Use calibration data for tuning.
3. Verify the rule emits the expected signal and that a single weak signal
   cannot trigger a ban. Keep the holdout untouched until evaluation.
4. Update the control-to-test mapping with registered CTest names or collected
   pytest node IDs. Run `python docs/threat-model/check-controls.py <build-dir>`
   from the repository root.
