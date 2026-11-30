extends Node3D

const Remote = preload("res://scenes/RemotePlayer.tscn")
const INTERPOLATION_MS := 100

var _views: Dictionary = {}
var _samples: Dictionary = {}


func clear() -> void:
	for id in _views:
		_views[id].queue_free()
	_views.clear()
	_samples.clear()


func receive(players: Dictionary, own_id: int, now: int) -> void:
	for id in _views.keys():
		if not players.has(id):
			_views[id].queue_free()
			_views.erase(id)
			_samples.erase(id)
	for id in players:
		if id == own_id:
			continue
		if not _views.has(id):
			var view := Remote.instantiate()
			add_child(view)
			view.get_node("Name").text = "Player %d" % id
			_views[id] = view
			_samples[id] = []
		var history: Array = _samples[id]
		var sample: Dictionary = players[id].duplicate()
		sample.time = now
		history.append(sample)
		if history.size() > 8:
			history.pop_front()


static func interpolate(history: Array, time: int) -> Dictionary:
	if history.is_empty():
		return {}
	var older: Dictionary = history[0]
	for i in range(1, history.size()):
		var newer: Dictionary = history[i]
		if int(newer.time) >= time:
			var weight := clampf(float(time - int(older.time)) /
				float(maxi(1, int(newer.time) - int(older.time))), 0.0, 1.0)
			var start: Vector2 = older.position
			return {"position": start.lerp(newer.position, weight),
				"flags": older.flags, "yaw": lerp_angle(older.yaw, newer.yaw, weight)}
		older = newer
	return older


func _process(_delta: float) -> void:
	var render_time := Time.get_ticks_msec() - INTERPOLATION_MS
	for id in _views:
		var sample := interpolate(_samples[id], render_time)
		var location: Vector2 = sample.position
		var view: Node3D = _views[id]
		view.position = Vector3(location.x, 0.0, location.y)
		view.rotation.y = -float(sample.yaw)
		view.visible = (int(sample.flags) & 1) != 0
