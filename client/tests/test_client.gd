extends GutTest

const Wire = preload("res://wire.gd")
const Prediction = preload("res://prediction.gd")
const Network = preload("res://net_client.gd")
const WorldView = preload("res://world_view.gd")
const Scoreboard = preload("res://scoreboard.gd")


func test_shared_protocol_vectors() -> void:
	var path := OS.get_environment("AEGISGUARD_WIRE_VECTORS")
	assert_true(FileAccess.file_exists(path), "shared protocol vectors are present")
	if not FileAccess.file_exists(path):
		return
	var fixture: Dictionary = JSON.parse_string(FileAccess.get_file_as_string(path))
	assert_eq(int(fixture.version), Wire.VERSION)
	assert_gt(fixture.vectors.size(), 0)
	for vector in fixture.vectors:
		var frame: PackedByteArray = str(vector.hex).hex_decode()
		assert_eq(Wire.valid(frame), vector.valid, vector.name)
		if vector.name == "hello":
			assert_eq(Wire.hello(), frame)
		elif vector.name == "input-movement":
			assert_eq(Wire.input_frame(1, Vector2.RIGHT, 0.0, Vector2(10, 10), 0, false, 0), frame)


func test_prediction_replays_only_unacknowledged_input() -> void:
	var prediction := Prediction.new()
	prediction.enabled = true
	var origin := Vector2(10, 10)
	var step := Vector2.RIGHT * (5.0 / 60.0)
	prediction.reconcile(origin, 0)
	prediction.sent(1, Vector2.RIGHT)
	prediction.sent(3, Vector2.RIGHT)
	assert_almost_eq(prediction.position.x, (origin + step * 2).x, 0.0001)
	prediction.reconcile(origin + step, 1)
	assert_eq(prediction.pending.size(), 1)
	assert_almost_eq(prediction.position.x, (origin + step * 2).x, 0.0001)
	prediction.reconcile(origin + step, 3)
	assert_eq(prediction.pending.size(), 0)
	assert_almost_eq(prediction.correction, step.x, 0.0001)
	prediction.clear()
	assert_false(prediction.ready)
	assert_eq(prediction.pending.size(), 0)


func test_interpolation_uses_older_buffered_samples() -> void:
	var samples := [
		{"time": 100, "position": Vector2(0, 2), "yaw": deg_to_rad(350), "flags": 1},
		{"time": 200, "position": Vector2(10, 4), "yaw": deg_to_rad(10), "flags": 1},
	]
	var midpoint := WorldView.interpolate(samples, 150)
	assert_eq(midpoint.position, Vector2(5, 3))
	assert_almost_eq(absf(angle_difference(midpoint.yaw, 0.0)), 0.0, 0.0001)
	assert_eq(WorldView.interpolate(samples, 50).position, Vector2(0, 2))
	assert_eq(WorldView.interpolate(samples, 400).position, Vector2(10, 4))


func test_connection_transition_sequence_and_retry() -> void:
	var client := Network.new()
	watch_signals(client)
	assert_false(Network.allows_transition("idle", "connected"))
	assert_false(Network.allows_transition("connecting", "connected"))
	client._set_state("connecting")
	client._set_state("authenticating")
	client._set_state("connected")
	client._set_state("error", "session closed")
	assert_eq(client.state, "error")
	assert_signal_emit_count(client, "state_changed", 4)
	assert_signal_emitted_with_parameters(client, "state_changed", ["error", "session closed"], 3)
	assert_true(Network.allows_transition("error", "connecting"))
	client.free()


func test_scoreboard_orders_server_ranks_and_bounds_feed() -> void:
	var board := Scoreboard.new()
	for victim in range(10, 16):
		board.kill(7, victim)
	assert_eq(board.score(7), 6)
	assert_eq(board.feed.size(), 5)
	assert_eq(board.feed[0], "7 eliminated 15")
	board.finish([{"id": 8, "score": 9}, {"id": 7, "score": 6}])
	assert_eq(board.ranking, "Round complete\n1. Player 8   9\n2. Player 7   6")
	board.reset()
	assert_eq(board.score(7), 0)
	assert_true(board.feed.is_empty())
	assert_eq(board.ranking, "")
