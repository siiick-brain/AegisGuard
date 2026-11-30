extends Node3D

const Wire = preload("res://wire.gd")
const Prediction = preload("res://prediction.gd")
const PlayerInput = preload("res://player_input.gd")
const Scoreboard = preload("res://scoreboard.gd")

@onready var network := $Network
@onready var local: Node3D = $LocalPlayer
@onready var camera: Camera3D = $LocalPlayer/Camera
@onready var world := $RemotePlayers
@onready var hud := $HUD

var _prediction := Prediction.new()
var _tick := 0
var _yaw := 0.0
var _pitch := 0.0
var _flags := 0
var _health := 0
var _fire := false
var _connected_at := 0
var _hits_until := 0
var _scoreboard := Scoreboard.new()
var _names: Array[int] = []
var _restriction := ""
var _problem := ""
var _snapshots := 0
var _remote_seen := false
var _moved := false
var _start_position := Vector2.ZERO
var _smoke := false
var _match := false
var _smoke_deadline := 0


func _ready() -> void:
	var args := OS.get_cmdline_user_args()
	_match = "--match" in args
	_smoke = "--smoke" in args or _match
	# A match run waits for the server to end a round: 10 kills or 300 seconds.
	_smoke_deadline = Time.get_ticks_msec() + (310000 if _match else 25000)
	var config := ConfigFile.new()
	if config.load(_arg(args, "--config", "res://client_config.cfg")) != OK:
		_problem = "Could not read the client configuration"
		if _smoke:
			get_tree().quit(1)
		return
	_prediction.configure(_arg(args, "--constants", "res://shared/sim_constants.json"))
	network.state_changed.connect(_on_state)
	network.snapshot_received.connect(_on_snapshot)
	network.event_received.connect(_on_event)
	network.configure(config)
	if not _smoke:
		Input.mouse_mode = Input.MOUSE_MODE_CAPTURED


func _arg(args: PackedStringArray, key: String, fallback: String) -> String:
	var index := args.find(key)
	return args[index + 1] if index >= 0 and index + 1 < args.size() else fallback


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and event.keycode == KEY_ESCAPE:
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	elif event is InputEventMouseMotion and Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
		_yaw += event.relative.x * 0.003
		_pitch = clampf(_pitch - event.relative.y * 0.003, -1.4, 1.4)
	elif event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		if Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
			_fire = true
		else:
			Input.mouse_mode = Input.MOUSE_MODE_CAPTURED


func _physics_process(_delta: float) -> void:
	if network.state != "connected" or not _prediction.ready:
		return
	var direction := PlayerInput.motion(_yaw)
	if _smoke:
		direction = Vector2.RIGHT if Time.get_ticks_msec() - _connected_at < 1800 else Vector2.ZERO
	if (_flags & 1) == 0:
		direction = Vector2.ZERO
	var sequence: int = network.send_input(direction, _yaw, _prediction.authoritative, _tick,
		_fire and (_flags & 1) != 0)
	if sequence > 0:
		_fire = false
		_prediction.sent(sequence, direction)


func _process(_delta: float) -> void:
	var now := Time.get_ticks_msec()
	var location := _prediction.position
	local.position = Vector3(location.x, 0.0, location.y)
	local.rotation.y = -_yaw - PI * 0.5
	camera.rotation.x = _pitch
	_draw_hud(now)
	if _smoke and now > _smoke_deadline:
		printerr("Smoke timeout snapshots=%d moved=%s remote=%s" % [_snapshots, _moved, _remote_seen])
		get_tree().quit(1)


func _on_state(value: String, reason: String) -> void:
	if _smoke:
		print("state=%s" % value)
	if value == "connecting":
		_prediction.clear()
		_fire = false
		world.clear()
		_names.clear()
		_scoreboard.reset()
		_restriction = ""
		_problem = ""
	elif value == "connected":
		_connected_at = Time.get_ticks_msec()
	elif value == "error":
		_problem = reason
		_prediction.clear()
		world.clear()
		if _smoke:
			printerr(reason)
			get_tree().quit(1)


func _on_snapshot(data: Dictionary) -> void:
	var players: Dictionary = data.players
	var own: Dictionary = players[network.player_id]
	var position: Vector2 = own.position
	_tick = data.tick
	_flags = own.flags
	_health = own.health
	if not _prediction.ready:
		_start_position = position
	_prediction.reconcile(position, data.ack)
	_names.assign(players.keys())
	_names.sort()
	world.receive(players, network.player_id, Time.get_ticks_msec())
	if _smoke:
		_snapshots += 1
		_remote_seen = _remote_seen or world.get_child_count() > 0
		_moved = _moved or position.distance_to(_start_position) > 0.1
		print("snapshot=%d correction=%.6f players=%d" %
			[_snapshots, _prediction.correction, players.size()])
		if not _match and _snapshots >= 200 and _remote_seen and _moved:
			print("result=pass moved=true remote=true prediction=%s" % _prediction.enabled)
			get_tree().quit()


func _on_event(frame: PackedByteArray) -> void:
	match frame[14]:
		1:
			if Wire.read_uint(frame, 15, 8) == network.player_id:
				_hits_until = Time.get_ticks_msec() + 220
		2:
			_scoreboard.kill(Wire.read_uint(frame, 15, 8), Wire.read_uint(frame, 23, 8))
		5:
			_scoreboard.reset()
		6:
			var rows: Array[Dictionary] = []
			for i in range(frame[23]):
				var offset := 24 + i * 10
				rows.append({"id": Wire.read_uint(frame, offset, 8),
					"score": Wire.read_uint(frame, offset + 8, 2)})
			if _match:
				_report_round(rows)
			_scoreboard.finish(rows)
		7:
			_problem = "Intent rejected (%d)" % Wire.read_uint(frame, 15, 2)
		8:
			var reason := Wire.read_uint(frame, 16, 2)
			if frame[15] == 2:
				network.stop("Disconnected by server (%d)" % reason)
			else:
				_restriction = "Restricted (%d)" % reason


func _report_round(rows: Array[Dictionary]) -> void:
	var mismatches := 0
	for row in rows:
		var counted := _scoreboard.score(row.id)
		print("round_end player=%d server=%d client=%d" % [row.id, row.score, counted])
		if counted != int(row.score):
			mismatches += 1
	print("result=%s rows=%d mismatches=%d" % ["pass" if mismatches == 0 else "fail", rows.size(), mismatches])
	get_tree().quit(0 if mismatches == 0 and not rows.is_empty() else 1)


func _draw_hud(now: int) -> void:
	hud.get_node("Status").text = "%s
%s" % [network.state.capitalize(), _problem]
	var rows: Array[String] = []
	for id in _names:
		if Input.is_physical_key_pressed(KEY_TAB):
			rows.append("Player %d   %d" % [id, _scoreboard.score(id)])
		else:
			rows.append("Player %d%s" % [id, " (you)" if id == network.player_id else ""])
	hud.get_node("Players").text = "
".join(rows)
	hud.get_node("Debug").text = "Position %s
Velocity %s
Ping %d ms
Correction %.3f%s" % [
		_prediction.position, _prediction.velocity, network.ping_ms, _prediction.correction,
		"" if _prediction.enabled else " (prediction disabled)"]
	hud.get_node("Combat").text = "%s
%s" % [_restriction,
		"Spawn protected" if (_flags & 2) != 0 else ""]
	hud.get_node("Feed").text = "
".join(_scoreboard.feed)
	hud.get_node("Ranking").text = _scoreboard.ranking
	hud.get_node("Crosshair").text = "×" if now < _hits_until else "+"
