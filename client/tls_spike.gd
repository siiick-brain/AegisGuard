extends SceneTree


func _initialize() -> void:
	quit(_probe())


func _probe() -> int:
	var args := OS.get_cmdline_user_args()
	if args.size() != 4 or not args[0].is_valid_int() or not args[3].is_valid_int():
		return _fail("Usage: port ca.pem token-file protocol-version")
	var port := args[0].to_int()
	var version := args[3].to_int()
	if port < 1 or port > 65535 or version < 1 or version > 255:
		return _fail("Port or protocol version is out of range")
	var ca := X509Certificate.new()
	if ca.load(args[1]) != OK:
		return _fail("Could not load the development CA")
	var credential := FileAccess.get_file_as_string(args[2]).strip_edges().hex_decode()
	if credential.size() != 32:
		return _fail("Expected a 32-byte development credential")

	var config := ConfigFile.new()
	if config.load("res://client_config.cfg") != OK:
		return _fail("Could not load the loopback configuration")
	var host := str(config.get_value("server", "host", ""))
	if host != "127.0.0.1":
		return _fail("The TLS probe requires the configured IPv4 loopback host")
	var tcp := StreamPeerTCP.new()
	var error := tcp.connect_to_host(host, port)
	if error != OK:
		return _fail("TCP connect error %d" % error)
	var deadline := Time.get_ticks_msec() + 3000
	while tcp.get_status() == StreamPeerTCP.STATUS_CONNECTING and Time.get_ticks_msec() < deadline:
		tcp.poll()
		OS.delay_msec(5)
	if tcp.get_status() != StreamPeerTCP.STATUS_CONNECTED:
		return _fail("TCP status %d" % tcp.get_status())

	var tls := StreamPeerTLS.new()
	error = tls.connect_to_stream(tcp, "localhost", TLSOptions.client(ca))
	if error != OK:
		return _fail("TLS setup error %d" % error)
	deadline = Time.get_ticks_msec() + 3000
	while tls.get_status() == StreamPeerTLS.STATUS_HANDSHAKING and Time.get_ticks_msec() < deadline:
		tls.poll()
		OS.delay_msec(5)
	if tls.get_status() != StreamPeerTLS.STATUS_CONNECTED:
		return _fail("TLS handshake status %d" % tls.get_status())
	print("TLS connected")

	var hello := PackedByteArray([0x41, 0x47, version, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, version])
	credential.append_array(hello)
	error = tls.put_data(credential)
	if error != OK:
		return _fail("HELLO write error %d" % error)
	deadline = Time.get_ticks_msec() + 500
	while Time.get_ticks_msec() < deadline:
		tls.poll()
		if tls.get_status() != StreamPeerTLS.STATUS_CONNECTED:
			print("Peer closed after HELLO")
			return 2
		OS.delay_msec(5)
	print("Connection open after HELLO")
	tls.disconnect_from_stream()
	return 0


func _fail(message: String) -> int:
	printerr(message)
	return 1
