# Rotate development keys

1. Generate the replacement development key and certificate outside the checkout.
2. Update the listener configuration and the test client's trust store. Keep
   the existing session and administration credentials separate.
3. Restart the local listener, verify the new chain and rerun the TLS controls.
4. Retire the old files after verification. If the change fails, restore the
   previous local configuration while investigating the failed control.
