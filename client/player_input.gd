extends RefCounted


static func motion(yaw: float) -> Vector2:
	var local := Vector2(
		int(Input.is_physical_key_pressed(KEY_D)) - int(Input.is_physical_key_pressed(KEY_A)),
		int(Input.is_physical_key_pressed(KEY_W)) - int(Input.is_physical_key_pressed(KEY_S))
	).limit_length()
	var forward := Vector2.from_angle(yaw)
	var right := Vector2(-forward.y, forward.x)
	return forward * local.y + right * local.x
