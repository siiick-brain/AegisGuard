extends Node

var Vnt = load("res://addons/gut/version_numbers.gd").VerNumTools


const LOCAL_FILE_PATH = "res://addons/gut/versions.json"
const REMOTE_FILE_PATH = "user://gut_temp_directory/versions.json"
const VERSION_ZERO = "0.0.0"

class VersionData:
	var _data := {}
	var data_issues = []
	const VERSION_ZERO = "0.0.0"

	var Vnt = load("res://addons/gut/version_numbers.gd").VerNumTools


	func is_gut_version_valid(gut_v, godot_v):
		if(_data.releases.has(gut_v)):
			var entry = _data.releases[gut_v]
			return Vnt.is_version_gte(godot_v, entry.godot_min) and Vnt.is_version_lte(godot_v, entry.godot_max)
		else:
			return false


	func parse_data(new_data):
		data_issues.clear()
		_data = {}
		if(typeof(new_data) == TYPE_STRING):
			_data = JSON.parse_string(new_data)
		elif(typeof(new_data) == TYPE_DICTIONARY):
			_data = new_data

		if(!_data.has('asset_library')):
			data_issues.append("asset_library entry missing")

		if(_data.has('releases')):
			for key in _data.releases:
				var entry = _data.releases[key]
				if(!entry.has('godot_min')):
					data_issues.append(str(key, ' missing godot_min'))
				if(!entry.has('godot_max')):
					data_issues.append(str(key, ' missing godot_max'))
		else:
			data_issues.append('missing releases entry')

		if(_data.has('branches')):
			for key in _data.branches:
				var entry = _data.branches[key]
				if(!entry.has('godot_min')):
					data_issues.append(str(key, ' missing godot_min'))
				if(!entry.has('godot_max')):
					data_issues.append(str(key, ' missing godot_max'))
		else:
			data_issues.append('missing branches entry')


	func parse_file(path):
		if(FileAccess.file_exists(path)):
			var text = GutUtils.get_file_as_text(path)
			parse_data(text)
		else:
			_data = {}


	func get_gut_version_for_godot_version(godot_v=null):
		var to_return = VERSION_ZERO
		if(is_empty()):
			return to_return

		if(godot_v == null):
			godot_v = GutUtils.version_numbers.make_godot_version_string()

		for key in _data.releases:
			var entry = _data.releases[key]
			if(Vnt.is_version_gte(godot_v, entry.godot_min) and Vnt.is_version_lte(godot_v, entry.godot_max)):
				if(Vnt.is_version_gte(key, to_return)):
					to_return = key

		if(to_return == VERSION_ZERO and _data.has('branches')):
			for key in _data.branches:
				var entry = _data.branches[key]
				if(Vnt.is_version_gte(godot_v, entry.godot_min) and Vnt.is_version_lte(godot_v, entry.godot_max)):
					to_return = key

		return to_return

	func is_empty():
		return _data.is_empty()

	func clear():
		_data.clear()
		data_issues.clear()

	## See comment in get_update_string
	# func is_in_asset_library(gut_v):
	# 	if(_data.has('asset_library')):
	# 		return _data.asset_library == gut_v
	# 	else:
	# 		return false

	func get_data():
		return _data.duplicate(true)


var local_data : VersionData = VersionData.new()
var remote_data : VersionData = VersionData.new()

var min_fetch_wait = 60 * 60 # 1 hour

signal download_completed()
signal updated()


func _url_formatter(url, link_text=null):
	if(link_text == null):
		return url
	else:
		return str(link_text, ':  ', url)


#------------
# Events
#------------
# Called when the HTTP request is completed.
func _is_branch_version(v : String):
	return v.find(".") == -1
#------------
# Public
#------------
func get_gut_version_for_godot_version(godot_v=null):
	var to_return = VERSION_ZERO
	if(godot_v == null):
		godot_v = GutUtils.version_numbers.make_godot_version_string()

	var remote_latest = remote_data.get_gut_version_for_godot_version(godot_v)
	var local_latest = local_data.get_gut_version_for_godot_version(godot_v)

	if(remote_latest == VERSION_ZERO and local_latest != VERSION_ZERO):
		to_return = local_latest
	elif(remote_latest != VERSION_ZERO and local_latest == VERSION_ZERO):
		to_return = remote_latest
	elif(_is_branch_version(remote_latest) and !_is_branch_version(local_latest)):
		to_return = local_latest
	elif(Vnt.is_version_gte(remote_latest, local_latest)):
		to_return = remote_latest
	else:
		to_return = local_latest

	return to_return


func is_gut_version_valid(gut_v =null, godot_v=null):
	if(gut_v == null):
		gut_v =  GutUtils.version_numbers.gut_version
		godot_v =  GutUtils.version_numbers.make_godot_version_string()

	if(!local_data.is_empty() and !remote_data.is_empty()):
		return local_data.is_gut_version_valid(gut_v, godot_v) or \
			remote_data.is_gut_version_valid(gut_v, godot_v)
	else:
		return true

## See comment in get_update_string
# func is_in_asset_library(gut_v):
# 	if(remote_data._data.has('asset_library')):
# 		return remote_data._data.asset_library == gut_v
# 	else:
# 		return false


func check_for_update():
	local_data.parse_file(LOCAL_FILE_PATH)
	if(FileAccess.file_exists(REMOTE_FILE_PATH)):
		remote_data.parse_file(REMOTE_FILE_PATH)

	updated.emit.call_deferred()


func check_for_update_with_fetch(_force=false):
	check_for_update()


func fetch_limit_wait_time():
	var remaining = -1
	if(remote_data.get_data().has("fetch_timestamp")):
		var time_since_last_fetch = Time.get_unix_time_from_system() - remote_data._data.fetch_timestamp
		return max(min_fetch_wait - time_since_last_fetch, 0.0)
	else:
		return -1


func get_days_since_last_fetch():
	var to_return = 99
	if(remote_data.get_data().has("fetch_timestamp")):
		var time_since_last_fetch = Time.get_unix_time_from_system() - remote_data._data.fetch_timestamp
		to_return = time_since_last_fetch / (60.0 * 60.0 * 24.0)
	return to_return


func is_empty():
	return local_data.is_empty() and remote_data.is_empty()


func get_all_data():
	return {
		local_data:local_data.get_data(),
		remote_data:remote_data.get_data()
	}
