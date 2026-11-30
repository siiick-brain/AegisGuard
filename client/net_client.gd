extends Node

signal state_changed(value: String, reason: String)
signal snapshot_received(data: Dictionary)
signal event_received(frame: PackedByteArray)

const Wire = preload("res://wire.gd")
const IO_LIMIT := 8192
const MAX_IN_FLIGHT := 12
const INPUT_INTERVAL_US := 18500
const STATE_TIMEOUT_MS := 6000
const IDLE_TIMEOUT_MS := 6000
const TRANSITIONS := {
	"idle": ["connecting", "error"],
	"connecting": ["authenticating", "error"],
	"authenticating": ["connected", "error"],
	"connected": ["error"],
	"error": ["error", "connecting"],
}

var state := "idle"
var player_id := 0
var ping_ms := -1
var _host := ""
var _hostname := ""
var _port := 0
var _token_file := ""
var _ca_file := ""
var _tcp: StreamPeerTCP
var _tls: StreamPeerTLS
var _deadline := 0
var _retry_at := 0
var _retry_delay := 500
var _sequence := 0
var _received_sequence := 0
var _ping_due := 0
var _rx := PackedByteArray()
var _tx := PackedByteArray()
var _options: TLSOptions
var _retry := false
var _pending_inputs: Array[int] = []
var _input_due := 0
var _input_full_since := 0


func configure(config: ConfigFile) -> bool:
	_host = str(config.get_value("server", "host", ""))
	_hostname = str(config.get_value("server", "tls_hostname", _host))
	_port = int(config.get_value("server", "port", 0))
	player_id = int(config.get_value("server", "player_id", 0))
	_token_file = str(config.get_value("server", "token_file", ""))
	_ca_file = str(config.get_value("server", "ca_path", ""))
	if _host.is_empty() or _hostname.is_empty() or _port < 1 or _port > 65535 or player_id <= 0:
		_fail("Invalid server address, port or player ID")
		return false
	var token_absolute := ProjectSettings.globalize_path(_token_file).simplify_path()
	var checkout := ProjectSettings.globalize_path("res://").trim_suffix("/").get_base_dir()
	var comparable_path := token_absolute.replace(String.chr(92), "/")
	var comparable_root := checkout.replace(String.chr(92), "/")
	if OS.get_name() == "Windows":
		comparable_path = comparable_path.to_lower()
		comparable_root = comparable_root.to_lower()
	if not token_absolute.is_absolute_path() or comparable_path.begins_with(comparable_root + "/"):
		_fail("Use an absolute token path outside the checkout")
		return false
	_token_file = token_absolute
	_retry = true
	_start()
	return true


func send_input(direction: Vector2, yaw: float, claimed: Vector2, tick: int, fire: bool) -> int:
	var now := Time.get_ticks_usec()
	if state != "connected" or _pending_inputs.size() >= MAX_IN_FLIGHT or now < _input_due:
		return 0
	_input_due = maxi(_input_due + INPUT_INTERVAL_US, now - 2000)
	_sequence += 1
	var message := Wire.input_frame(_sequence, direction.limit_length(), yaw, claimed, tick,
		fire, Time.get_ticks_msec())
	if not _enqueue(message):
		return 0
	_pending_inputs.append(_sequence)
	if _pending_inputs.size() == MAX_IN_FLIGHT:
		_input_full_since = Time.get_ticks_msec()
	return _sequence


func stop(reason: String) -> void:
	_retry = false
	_fail(reason)


func _start() -> void:
	var ca := X509Certificate.new()
	if ca.load(_ca_file) != OK:
		_fail("Could not load the configured development CA")
		return
	_options = TLSOptions.client(ca)
	_tcp = StreamPeerTCP.new()
	_tls = null
	_sequence = 0
	_received_sequence = 0
	_pending_inputs.clear()
	_input_due = 0
	_input_full_since = 0
	ping_ms = -1
	_rx.clear()
	_tx.clear()
	_deadline = Time.get_ticks_msec() + STATE_TIMEOUT_MS
	_set_state("connecting")
	if _tcp.connect_to_host(_host, _port) != OK:
		_fail("TCP connection failed")


func _process(_delta: float) -> void:
	var now := Time.get_ticks_msec()
	if state == "error" and _retry and now >= _retry_at:
		_start()
	if state not in ["connecting", "authenticating", "connected"]:
		return
	if _input_full_since > 0 and now - _input_full_since >= STATE_TIMEOUT_MS:
		_fail("Server did not acknowledge pending input")
		return
	if now >= _deadline:
		_fail("Server did not reply in time")
		return
	if _tls == null:
		_tcp.poll()
		match _tcp.get_status():
			StreamPeerTCP.STATUS_CONNECTED:
				_tls = StreamPeerTLS.new()
				if _tls.connect_to_stream(_tcp, _hostname, _options) != OK:
					_fail("TLS setup failed")
			StreamPeerTCP.STATUS_ERROR, StreamPeerTCP.STATUS_NONE:
				_fail("TCP connection closed")
		return

	_tls.poll()
	var status := _tls.get_status()
	if status == StreamPeerTLS.STATUS_HANDSHAKING:
		return
	if status != StreamPeerTLS.STATUS_CONNECTED:
		_fail("TLS connection closed or certificate rejected")
		return
	if state == "connecting" and not _authenticate():
		return
	if state == "connected" and now >= _ping_due:
		_sequence += 1
		_ping_due = now + 500
		if not _enqueue(Wire.ping(_sequence, now)):
			return
	if not _flush():
		return
	_receive(now)


func _authenticate() -> bool:
	var text := FileAccess.get_file_as_string(_token_file).strip_edges().to_lower()
	if text.length() != 64:
		_fail("Expected a 32-byte demo token")
		return false
	for i in range(text.length()):
		if not "0123456789abcdef".contains(text[i]):
			_fail("Expected a hexadecimal demo token")
			return false
	var message := text.hex_decode()
	message.append_array(Wire.hello())
	_set_state("authenticating")
	return _enqueue(message)


func _enqueue(frame: PackedByteArray) -> bool:
	if _tx.size() + frame.size() > IO_LIMIT:
		_fail("Output buffer is full")
		return false
	_tx.append_array(frame)
	return true


func _flush() -> bool:
	if _tx.is_empty():
		return true
	var sent := _tls.put_partial_data(_tx)
	if int(sent[0]) == ERR_BUSY:
		return true
	if int(sent[0]) != OK:
		_fail("TLS write failed")
		return false
	_tx = _tx.slice(int(sent[1]))
	return true


func _receive(now: int) -> void:
	var received := _tls.get_partial_data(IO_LIMIT - _rx.size())
	if int(received[0]) == ERR_BUSY:
		return
	if int(received[0]) not in [OK, ERR_BUSY]:
		_fail("TLS read failed")
		return
	_rx.append_array(received[1])
	while not _rx.is_empty():
		var size := Wire.frame_size(_rx)
		if size < 0:
			_fail("Invalid server frame header")
			return
		if size == 0 or size > _rx.size():
			return
		var frame := _rx.slice(0, size)
		_rx = _rx.slice(size)
		var sequence := Wire.read_uint(frame, 6, 8)
		if not Wire.valid(frame) or sequence <= _received_sequence:
			_fail("Invalid or replayed server frame")
			return
		_received_sequence = sequence
		match frame[3]:
			Wire.SNAPSHOT:
				var data := Wire.snapshot(frame)
				if data.players.size() != frame[30] or not data.players.has(player_id):
					_fail("Configured player is missing from the snapshot")
					return
				while not _pending_inputs.is_empty() and _pending_inputs[0] <= int(data.ack):
					_pending_inputs.pop_front()
				if _pending_inputs.size() < MAX_IN_FLIGHT:
					_input_full_since = 0
				if state == "authenticating":
					_retry_delay = 500
					_set_state("connected")
				_deadline = now + IDLE_TIMEOUT_MS
				snapshot_received.emit(data)
			Wire.EVENT:
				event_received.emit(frame)
				if state == "error":
					return
			Wire.PONG:
				var timestamp := Wire.read_uint(frame, Wire.HEADER, 8)
				if timestamp >= 0 and timestamp <= now:
					ping_ms = now - timestamp
			_:
				_fail("Unexpected server frame type")
				return


func _fail(reason: String) -> void:
	if _tls != null:
		_tls.disconnect_from_stream()
		_tls = null
	if _tcp != null:
		_tcp.disconnect_from_host()
		_tcp = null
	_options = null
	_rx.clear()
	_tx.clear()
	_retry_at = Time.get_ticks_msec() + _retry_delay
	_retry_delay = mini(_retry_delay * 2, 8000)
	_set_state("error", reason)


static func allows_transition(current: String, next: String) -> bool:
	return TRANSITIONS.has(current) and next in TRANSITIONS[current]


func _set_state(value: String, reason := "") -> void:
	if not allows_transition(state, value):
		push_error("Invalid client connection state transition")
		return
	state = value
	state_changed.emit(value, reason)
