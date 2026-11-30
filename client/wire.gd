extends RefCounted

const VERSION := 4
const HEADER := 14
const MAX_PAYLOAD := 385
const HELLO := 0
const INPUT_FRAME := 3
const SNAPSHOT := 4
const EVENT := 5
const PING := 6
const PONG := 7


static func read_uint(data: PackedByteArray, offset: int, size: int) -> int:
	var value := 0
	for i in range(offset, offset + size):
		value = (value << 8) | data[i]
	return value


static func read_signed(data: PackedByteArray, offset: int, size: int) -> int:
	var value := read_uint(data, offset, size)
	var sign := 1 << (8 * size - 1)
	return value - (sign << 1) if value & sign else value


static func _put(data: PackedByteArray, value: int, size: int) -> void:
	for i in range(size - 1, -1, -1):
		data.append((value >> (8 * i)) & 255)


static func _header(kind: int, size: int, sequence: int) -> PackedByteArray:
	var data := PackedByteArray([65, 71, VERSION, kind])
	_put(data, size, 2)
	_put(data, sequence, 8)
	return data


static func hello() -> PackedByteArray:
	var data := _header(HELLO, 2, 0)
	_put(data, VERSION, 2)
	return data


static func ping(sequence: int, now: int) -> PackedByteArray:
	var data := _header(PING, 8, sequence)
	_put(data, now, 8)
	return data


static func input_frame(sequence: int, direction: Vector2, yaw: float,
		claimed: Vector2, tick: int, fire: bool, now: int) -> PackedByteArray:
	var data := _header(INPUT_FRAME, 31, sequence)
	_put(data, roundi(direction.x * 1000.0), 2)
	_put(data, roundi(direction.y * 1000.0), 2)
	_put(data, roundi(fposmod(yaw, TAU) / TAU * 65536.0) & 65535, 2)
	_put(data, roundi(claimed.x * 1000.0), 4)
	_put(data, roundi(claimed.y * 1000.0), 4)
	_put(data, tick, 8)
	_put(data, int(fire), 1)
	_put(data, now, 8)
	return data


static func frame_size(data: PackedByteArray) -> int:
	if data.size() < HEADER:
		return 0
	if data[0] != 65 or data[1] != 71 or data[2] != VERSION or data[3] > PONG:
		return -1
	var payload_size := read_uint(data, 4, 2)
	var sequence := read_uint(data, 6, 8)
	if payload_size > MAX_PAYLOAD or ((data[3] == HELLO) != (sequence == 0)):
		return -1
	return HEADER + payload_size


static func valid(frame: PackedByteArray) -> bool:
	var length := frame_size(frame)
	if length <= 0 or length != frame.size():
		return false
	var n := length - HEADER
	match frame[3]:
		HELLO:
			return n == 2 and read_uint(frame, HEADER, 2) == VERSION
		1:
			return n == 14 and _valid_move(frame)
		2:
			return n == 10
		INPUT_FRAME:
			return n == 31 and _valid_move(frame) and frame[36] <= 1
		SNAPSHOT:
			if n < 17 or (n - 17) % 23 != 0 or frame[30] > 16 or n != 17 + frame[30] * 23:
				return false
			for i in range(frame[30]):
				var p := 31 + 23 * i
				if read_uint(frame, p, 8) == 0 or frame[p + 22] > 3:
					return false
			return true
		EVENT:
			return _valid_event(frame, n)
		PING, PONG:
			return n == 8
	return false


static func _valid_move(frame: PackedByteArray) -> bool:
	return absi(read_signed(frame, 14, 2)) <= 1000 and absi(read_signed(frame, 16, 2)) <= 1000


static func _valid_event(frame: PackedByteArray, size: int) -> bool:
	if size < 1:
		return false
	match frame[14]:
		1:
			return size == 27 and read_uint(frame, 15, 8) != 0 and read_uint(frame, 23, 8) != 0 and read_uint(frame, 31, 2) > 0
		2:
			return size == 25 and read_uint(frame, 15, 8) != 0 and read_uint(frame, 23, 8) != 0
		3, 4:
			return size == 17 and read_uint(frame, 15, 8) != 0
		5:
			return size == 9
		6:
			if size < 10 or frame[23] > 16 or size != 10 + frame[23] * 10:
				return false
			for i in range(frame[23]):
				if read_uint(frame, 24 + 10 * i, 8) == 0:
					return false
			return true
		7:
			return size == 3 and read_uint(frame, 15, 2) > 0
		8:
			return size == 4 and frame[15] in [1, 2] and read_uint(frame, 16, 2) > 0
	return false


static func snapshot(frame: PackedByteArray) -> Dictionary:
	var players: Dictionary = {}
	for i in range(frame[30]):
		var p := 31 + 23 * i
		var id := read_uint(frame, p, 8)
		players[id] = {
			"position": Vector2(read_signed(frame, p + 8, 4), read_signed(frame, p + 12, 4)) * 0.001,
			"yaw": read_uint(frame, p + 16, 2) * TAU / 65536.0,
			"health": read_uint(frame, p + 18, 4),
			"flags": frame[p + 22],
		}
	return {"tick": read_uint(frame, 14, 8), "ack": read_uint(frame, 22, 8), "players": players}
