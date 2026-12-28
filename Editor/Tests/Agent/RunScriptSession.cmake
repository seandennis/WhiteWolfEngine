# Plays an agent that makes a game with the compiler: it starts the editor as an agent starts it, writes
# a script with a mistake, reads what the compiler says of it, mends it, builds and plays it, and builds
# it again while the game plays (docs/DECISIONS.md, D-140). Then it runs one test case that builds a
# project's scripts too, so that everything that runs a compiler for scripts is one entry of CTest.
#
#   cmake -DEDITOR=<WhiteWolfEditor executable> -DTESTS=<EditorTests executable>
#       -DTEST_CASE=<name of the case> -DOUTPUT=<directory to write in> -P RunScriptSession.cmake
#
# The project, and the messages that the editor is given, are in <OUTPUT>/ScriptSession, which is made
# anew, and stay there until the next run. What both programs write goes to the output of this script,
# in which CTest looks for a leak and for a case that was not found.

cmake_minimum_required(VERSION 3.25)

if(NOT EDITOR OR NOT TESTS OR NOT TEST_CASE OR NOT OUTPUT)
    message(FATAL_ERROR "Pass -DEDITOR=<executable>, -DTESTS=<executable>, -DTEST_CASE=<name> and "
        "-DOUTPUT=<directory>.")
endif()
if(NOT IS_ABSOLUTE "${OUTPUT}")
    message(FATAL_ERROR "OUTPUT must be a whole path: ${OUTPUT}")
endif()

# How long the session waits for one build, the longest that Script.Build takes, and how long each of
# the two programs may run, in seconds. The entry's own limit in CTest is above the two together, so that
# the program that does not end is named here.
set(build_wait_seconds 600)
set(session_limit_seconds 900)
set(test_case_limit_seconds 780)

set(root "${OUTPUT}/ScriptSession")
set(messages_file "${root}/Session.jsonl")
file(REMOVE_RECURSE "${root}")
file(MAKE_DIRECTORY "${root}")

# ---------------------------------------------------------------------------------------------------
# The script: while its key is down, it moves its entity along X.

set(first_header [==[
#pragma once

#include "CoreMinimal.h"

#include "Input/Key.h"
#include "Object/ObjectMacros.h"
#include "Scripting/Script.h"

WCLASS()
class WMover : public WScript
{
	WW_DECLARE_CLASS(WMover, WScript)

public:
	/** How fast the script moves its entity, in metres a second. */
	WPROPERTY()
	float Speed = 1.5f;

	WPROPERTY()
	EKey MoveKey = EKey::D;

protected:
	void Tick(double DeltaSeconds) override;
};
]==])

set(source [==[
#include "Mover.h"

#include "Math/Transform.h"
#include "Scene/Entity.h"
#include "Scene/Scene.h"

void WMover::Tick(double DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetScene()->IsKeyDown(MoveKey))
	{
		FTransform Transform = GetOwner()->GetRelativeTransform();
		Transform.Location.x += Speed * DeltaSeconds;
		GetOwner()->SetRelativeTransform(Transform);
	}
}
]==])
string(REPLACE "+= Speed" "+= Spede" source_with_mistake "${source}")

# The line of the mistake, counted from 1.
string(FIND "${source_with_mistake}" "Spede" mistake_position)
string(SUBSTRING "${source_with_mistake}" 0 ${mistake_position} text_before_mistake)
string(REGEX MATCHALL "\n" line_ends "${text_before_mistake}")
list(LENGTH line_ends mistake_line)
math(EXPR mistake_line "${mistake_line} + 1")

# What the agent goes on to write while the game plays: another default, and one more property.
string(REPLACE "Speed = 1.5f;" "Speed = 5.0f;\n\n\tWPROPERTY()\n\tfloat Boost = 2.5f;" second_header "${first_header}")

# ---------------------------------------------------------------------------------------------------
# The messages. Each call of a tool is given the next number, by which its answer is found.

# The entity 1 is the player with the script 2, and the entity 3 the eyes of the game with the camera 4:
# the first identifiers of a new scene. The answers of what makes them are held against these.
set(player 1)
set(mover 2)
set(eyes 3)
set(camera 4)

set(messages "")
set(call_count 0)

# Adds a line to the messages.
function(ww_add_message message)
    string(APPEND messages "${message}\n")
    set(messages "${messages}" PARENT_SCOPE)
endfunction()

# Adds a call of the tool <name> with <arguments>, a JSON object, and sets <variable> to its number.
function(ww_add_call variable name arguments)
    math(EXPR id "${call_count} + 1")
    ww_add_message("{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"tools/call\",\"params\":{\"name\":\"${name}\",\"arguments\":${arguments}}}")
    set(messages "${messages}" PARENT_SCOPE)
    set(call_count ${id} PARENT_SCOPE)
    set(${variable} ${id} PARENT_SCOPE)
endfunction()

# Adds a Script.Write that replaces <file> with <text>, and sets <variable> to its number.
function(ww_add_write variable file text)
    string(REPLACE "\\" "\\\\" text "${text}")
    string(REPLACE "\"" "\\\"" text "${text}")
    string(REPLACE "\t" "\\t" text "${text}")
    string(REPLACE "\n" "\\n" text "${text}")
    ww_add_call(id "Script.Write" "{\"File\":\"${file}\",\"Text\":\"${text}\",\"Overwrite\":true}")
    set(messages "${messages}" PARENT_SCOPE)
    set(call_count ${call_count} PARENT_SCOPE)
    set(${variable} ${id} PARENT_SCOPE)
endfunction()

set(build_arguments "{\"WaitSeconds\":${build_wait_seconds}}")

ww_add_message([=[{"jsonrpc":"2.0","id":"initialize","method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"ScriptSessionTest","version":"1.0.0"}}}]=])
ww_add_message([=[{"jsonrpc":"2.0","method":"notifications/initialized"}]=])

ww_add_call(new_project "Project.New" "{\"Directory\":\"${root}/Game\",\"Name\":\"Game\"}")
ww_add_call(create_script "Script.Create" [=[{"Name":"Mover"}]=])
ww_add_write(write_first_header "Source/Mover.h" "${first_header}")
ww_add_write(write_mistake "Source/Mover.cpp" "${source_with_mistake}")
ww_add_call(build_mistake "Script.Build" "${build_arguments}")
ww_add_write(write_mend "Source/Mover.cpp" "${source}")
ww_add_call(build_mend "Script.Build" "${build_arguments}")
ww_add_call(status_after_mend "Script.GetStatus" "{}")

ww_add_call(create_player "Entity.Create" [=[{"Name":"Player"}]=])
ww_add_call(add_mover "Component.Add" "{\"Entity\":${player},\"Class\":\"WMover\"}")
ww_add_call(set_speed "Object.SetProperty" "{\"Object\":${mover},\"Property\":\"Speed\",\"Value\":3}")
ww_add_call(create_eyes "Entity.Create" [=[{"Name":"Eyes"}]=])
ww_add_call(add_camera "Component.Add" "{\"Entity\":${eyes},\"Class\":\"WCameraComponent\"}")

# Ten frames without the key, in which nothing may move, and a second with it.
ww_add_call(start_game "Play.Start" "{}")
ww_add_call(step_without_key "Play.Step" [=[{"Frames":10}]=])
ww_add_call(press_key "Play.SetKey" [=[{"Key":"D","Down":true}]=])
ww_add_call(step_with_key "Play.Step" [=[{"Frames":60}]=])
ww_add_call(get_transform "Object.GetProperty" "{\"Object\":${player},\"Property\":\"RelativeTransform\"}")
ww_add_call(capture_game "Viewport.Capture" [=[{"Width":64,"Height":64}]=])

ww_add_write(write_second_header "Source/Mover.h" "${second_header}")
ww_add_call(build_during_game "Script.Build" "${build_arguments}")
ww_add_call(stop_game "Play.Stop" "{}")
ww_add_call(status_after_game "Script.GetStatus" "{}")
ww_add_call(get_speed "Object.GetProperty" "{\"Object\":${mover},\"Property\":\"Speed\"}")
ww_add_call(get_boost "Object.GetProperty" "{\"Object\":${mover},\"Property\":\"Boost\"}")

file(WRITE "${messages_file}" "${messages}")

# ---------------------------------------------------------------------------------------------------
# The session.

execute_process(
    COMMAND "${EDITOR}" --mcp
    INPUT_FILE "${messages_file}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE errors
    RESULT_VARIABLE result
    TIMEOUT ${session_limit_seconds})

message(STATUS "Standard output of the editor:\n${output}")
message(STATUS "Standard error of the editor:\n${errors}")

# The answer to the call <id> is the variable answer_<id>. The output is taken apart by hand, because a
# CMake list would not keep lines with square brackets and semicolons apart.
set(rest "${output}")
set(answer_count 0)
string(FIND "${rest}" "\n" line_end)
while(NOT line_end EQUAL -1)
    string(SUBSTRING "${rest}" 0 ${line_end} line)
    math(EXPR line_end "${line_end} + 1")
    string(SUBSTRING "${rest}" ${line_end} -1 rest)
    string(JSON id ERROR_VARIABLE json_error GET "${line}" id)
    if(json_error)
        message(FATAL_ERROR "The editor wrote a line that is no answer (${json_error}): ${line}")
    endif()
    set(answer_${id} "${line}")
    math(EXPR answer_count "${answer_count} + 1")
    string(FIND "${rest}" "\n" line_end)
endwhile()

# Sets <variable> to the text at <index> of the answer to the call <id> of <name>, and ends the test where
# there is none or where the call did not end as <is_error>, true or false, says.
function(ww_get_text variable id name is_error index)
    if(NOT DEFINED answer_${id})
        message(FATAL_ERROR "The editor did not answer ${name} (message ${id}); it ended with '${result}'.")
    endif()
    string(JSON was_error ERROR_VARIABLE json_error GET "${answer_${id}}" result isError)
    if(json_error OR (is_error AND NOT was_error) OR (was_error AND NOT is_error))
        message(FATAL_ERROR "${name} (message ${id}) should have ended with isError ${is_error}: ${answer_${id}}")
    endif()
    string(JSON text ERROR_VARIABLE json_error GET "${answer_${id}}" result content ${index} text)
    if(json_error)
        message(FATAL_ERROR "${name} (message ${id}) has no text ${index} (${json_error}): ${answer_${id}}")
    endif()
    set(${variable} "${text}" PARENT_SCOPE)
endfunction()

# Ends the test unless the value at a path of keys, the arguments after <expected>, in what the call <id> of
# <name> returned is <expected>.
function(ww_expect_value id name expected)
    ww_get_text(text ${id} "${name}" false 0)
    string(JSON value ERROR_VARIABLE json_error GET "${text}" ${ARGN})
    if(json_error OR NOT value STREQUAL expected)
        message(FATAL_ERROR "${name} (message ${id}) should say ${expected} for ${ARGN}: ${text}")
    endif()
endfunction()

# Ends the test unless the call <id> of Script.Build found a build that ended. One that is still running has
# neither failed nor succeeded, and everything after it in the session would fail for a reason of its own.
function(ww_expect_build_end id)
    if(DEFINED answer_${id})
        string(JSON text ERROR_VARIABLE json_error GET "${answer_${id}}" result content 0 text)
        string(JSON state ERROR_VARIABLE json_error GET "${text}" State)
        if(state STREQUAL "Building")
            message(FATAL_ERROR "The build of message ${id} did not end within the ${build_wait_seconds} seconds "
                "that the session waits for one. Its logs are in ${root}/Game/Intermediate/Scripts.")
        endif()
    endif()
endfunction()

# Ends the test unless <value>, which is <what> in the answer to the call <id>, is a number between <low> and
# <high>. A property that is a float, and a place that is a sum of many steps, are not to the last bit what
# they are in decimals.
function(ww_expect_between id what value low high)
    if(NOT value GREATER low OR NOT value LESS high)
        message(FATAL_ERROR "${what} (message ${id}) should be between ${low} and ${high}: ${value}")
    endif()
endfunction()

ww_expect_value(${new_project} "Project.New" "Game" Name)
ww_expect_value(${create_script} "Script.Create" "WMover" Class)
ww_expect_value(${write_first_header} "Script.Write" "Source/Mover.h" File)
ww_expect_value(${write_mistake} "Script.Write" "Source/Mover.cpp" File)

# The build of the mistake fails, and says where the mistake is: in the sentence for whoever reads it, and in
# the details, from which an agent takes the file and the line. GCC and Clang have no codes for errors.
ww_expect_build_end(${build_mistake})
ww_get_text(sentence ${build_mistake} "Script.Build of the mistake" true 0)
ww_get_text(details ${build_mistake} "Script.Build of the mistake" true 1)
string(FIND "${sentence}" "Source/Mover.cpp(${mistake_line}," position)
if(position EQUAL -1)
    message(FATAL_ERROR "The sentence of the build (message ${build_mistake}) does not name line ${mistake_line} "
        "of Source/Mover.cpp: ${sentence}")
endif()
if(CMAKE_HOST_WIN32)
    set(expected_code "C2065")
else()
    set(expected_code "")
endif()
set(is_mistake_found false)
string(JSON diagnostic_count ERROR_VARIABLE json_error LENGTH "${details}" Diagnostics)
if(json_error)
    message(FATAL_ERROR "The details of the build (message ${build_mistake}) have no Diagnostics (${json_error}): "
        "${details}")
endif()
if(diagnostic_count GREATER 0)
    math(EXPR last_index "${diagnostic_count} - 1")
    foreach(index RANGE ${last_index})
        foreach(key IN ITEMS File Line Severity Message)
            string(JSON diagnostic_${key} ERROR_VARIABLE json_error GET "${details}" Diagnostics ${index} ${key})
        endforeach()
        # The editor writes no Code where the compiler gave none, and CMake reads a member that is not there as
        # the name of what it did not find, not as an empty text: a read that fails is a diagnostic without one.
        string(JSON diagnostic_Code ERROR_VARIABLE code_error GET "${details}" Diagnostics ${index} Code)
        if(code_error)
            set(diagnostic_Code "")
        endif()
        string(FIND "${diagnostic_Message}" "Spede" position)
        if(diagnostic_File STREQUAL "Source/Mover.cpp" AND diagnostic_Line EQUAL mistake_line
            AND diagnostic_Severity STREQUAL "Error" AND diagnostic_Code STREQUAL expected_code
            AND NOT position EQUAL -1)
            set(is_mistake_found true)
        endif()
    endforeach()
endif()
if(NOT is_mistake_found)
    message(FATAL_ERROR "The details of the build (message ${build_mistake}) do not have the error "
        "'${expected_code}' at line ${mistake_line} of Source/Mover.cpp: ${details}")
endif()

# Mended, it is built, and loaded before the next command is carried out.
ww_expect_value(${write_mend} "Script.Write" "Source/Mover.cpp" File)
ww_expect_build_end(${build_mend})
ww_expect_value(${build_mend} "Script.Build of the mend" "Succeeded" State)
ww_expect_value(${build_mend} "Script.Build of the mend" "Waits" Reload)
ww_expect_value(${status_after_mend} "Script.GetStatus" "Loaded" State)
ww_expect_value(${status_after_mend} "Script.GetStatus" "WMover" Classes 0)

ww_expect_value(${create_player} "Entity.Create" ${player} Id)
ww_expect_value(${add_mover} "Component.Add" ${mover} Id)
ww_get_text(text ${set_speed} "Object.SetProperty" false 0)
ww_expect_value(${create_eyes} "Entity.Create" ${eyes} Id)
ww_expect_value(${add_camera} "Component.Add" ${camera} Id)

# At three metres a second for a second, and not in the ten frames before the key went down: with those the
# player would be half a metre further, and at the speed that the class has by default half as far.
ww_expect_value(${start_game} "Play.Start" "Playing" State)
ww_expect_value(${step_without_key} "Play.Step" 10 Frame)
ww_expect_value(${press_key} "Play.SetKey" "D" HeldKeys 0)
ww_expect_value(${step_with_key} "Play.Step" 70 Frame)
ww_get_text(text ${get_transform} "Object.GetProperty" false 0)
string(JSON place ERROR_VARIABLE json_error GET "${text}" Location 0)
ww_expect_between(${get_transform} "The place of the player along X" "${place}" 2.999999 3.000001)
ww_expect_value(${capture_game} "Viewport.Capture" "Game" View)
string(JSON content_type ERROR_VARIABLE json_error GET "${answer_${capture_game}}" result content 1 type)
if(NOT content_type STREQUAL "image")
    message(FATAL_ERROR "Viewport.Capture (message ${capture_game}) has no picture: ${answer_${capture_game}}")
endif()

# What is built while the game plays waits for its end, and is then loaded with the scene.
ww_expect_value(${write_second_header} "Script.Write" "Source/Mover.h" File)
ww_expect_build_end(${build_during_game})
ww_expect_value(${build_during_game} "Script.Build during the game" "Succeeded" State)
ww_expect_value(${build_during_game} "Script.Build during the game" "WaitsForGame" Reload)
ww_expect_value(${stop_game} "Play.Stop" 70 PlayedFrames)
ww_expect_value(${stop_game} "Play.Stop" "ON" ScriptsWaiting)
ww_expect_value(${status_after_game} "Script.GetStatus" "Loaded" State)
ww_expect_value(${status_after_game} "Script.GetStatus" "WMover" Classes 0)

# The speed that was set is kept, though the class has another default now, and the new property is there.
ww_get_text(speed ${get_speed} "Object.GetProperty of Speed" false 0)
ww_expect_between(${get_speed} "The speed after the scripts were loaded again" "${speed}" 2.999999 3.000001)
ww_get_text(boost ${get_boost} "Object.GetProperty of Boost" false 0)
ww_expect_between(${get_boost} "The new property of the script" "${boost}" 2.499999 2.500001)

if(NOT result EQUAL 0)
    message(FATAL_ERROR "The editor ended with '${result}' instead of 0.")
endif()
math(EXPR expected_count "${call_count} + 1")
if(NOT answer_count EQUAL expected_count)
    message(FATAL_ERROR "The editor wrote ${answer_count} answers to ${call_count} calls and a handshake.")
endif()
message(STATUS "The editor served the session as expected.")

# ---------------------------------------------------------------------------------------------------
# The test case. What it writes goes to the output of this script.

execute_process(
    COMMAND "${TESTS}" "--test-case=${TEST_CASE}" --no-skip
    RESULT_VARIABLE result
    TIMEOUT ${test_case_limit_seconds})
if(NOT result EQUAL 0)
    message(FATAL_ERROR "The test case '${TEST_CASE}' ended with '${result}' instead of 0.")
endif()
