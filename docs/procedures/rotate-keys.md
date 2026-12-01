# Rotate development keys

1. Generate the replacement development key and certificate outside the checkout.
2. Update the listener configuration and the test client's trust store. Keep
   the existing session and administration credentials separate.
3. Restart the local listener, verify the new chain and rerun the TLS controls.
4. Retire the old files after verification. If the change fails, restore the
   previous local configuration while investigating the failed control.

`tests/python/test_key_rotation.py` runs this procedure against a live local
server. After the restart the old CA fails verification, the old token is
refused and the new chain and token connect.
