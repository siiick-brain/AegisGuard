extends RefCounted

const MAX_UNACKED := 128

var position := Vector2.ZERO
var authoritative := Vector2.ZERO
var velocity := Vector2.ZERO
var correction := 0.0
var speed := 5.0
var step_seconds := 1.0 / 60.0
var bounds := Vector2(100.0, 100.0)
var enabled := false
var ready := false
var pending: Array[Dictionary] = []


func configure(path: String) -> bool:
	enabled = false
	if not FileAccess.file_exists(path):
		return false
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not data is Dictionary:
		return false
	for key in ["max_speed", "fixed_delta_seconds", "world_width", "world_height"]:
		var value: Variant = data.get(key)
		if typeof(value) not in [TYPE_FLOAT, TYPE_INT] or not is_finite(float(value)) or value <= 0:
			return false
	speed = float(data.max_speed)
	step_seconds = float(data.fixed_delta_seconds)
	bounds = Vector2(data.world_width, data.world_height)
	enabled = true
	return true


func clear() -> void:
	ready = false
	velocity = Vector2.ZERO
	correction = 0.0
	pending.clear()


func sent(sequence: int, direction: Vector2) -> void:
	if not enabled or not ready:
		return
	if pending.size() == MAX_UNACKED:
		pending.pop_front()
	pending.append({"sequence": sequence, "direction": direction})
	velocity = direction.limit_length() * speed
	position = _advance(position, direction)


func reconcile(location: Vector2, ack: int) -> void:
	var previous := position
	authoritative = location
	position = location
	while not pending.is_empty() and int(pending[0].sequence) <= ack:
		pending.pop_front()
	if enabled:
		for entry in pending:
			position = _advance(position, entry.direction)
	correction = previous.distance_to(position) if ready else 0.0
	ready = true


func _advance(location: Vector2, direction: Vector2) -> Vector2:
	return (location + direction.limit_length() * speed * step_seconds).clamp(Vector2.ZERO, bounds)
