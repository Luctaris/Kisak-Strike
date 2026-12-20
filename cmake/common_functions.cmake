#pragma once lol
if(DEFINED common_functions_cmake)
    return() #return exits entire file
endif()
set(common_functions_cmake "defined")

#$MacroRequired <Macro> [DefaultValue]
macro (MacroRequired MacroName)
    set(ExtraMacroArgs ${ARGN})
    list(LENGTH ExtraMacroArgs NumExtraMacroArgs)
    if(NOT DEFINED ${MacroName})
        if(NumExtraMacroArgs GREATER 0)
            set(${MacroName} ${ARGV1})
            message(STATUS "Using Default value ${ARGV1} for RequiredMacro ${MacroName}")
        else()
            message(FATAL_ERROR "Required Macro ${MacroName} does not exist!")
        endif()
    endif()
endmacro()

#The folder for the libraries that the game loads. Nothing is loaded from the build or source folders,
#so that the game folder works on its own.
function (GetGameBinDir OutVariable)
    get_filename_component(GameBinDir "${SRCDIR}/../game/bin${PLATSUBDIR}" ABSOLUTE)
    set(${OutVariable} "${GameBinDir}" PARENT_SCOPE)
endfunction()

#Makes a target look for its libraries in the game's bin folder.
#TargetDir is the folder of the target itself. The path is relative to it ($ORIGIN), so the game folder can be moved.
function (UseGameBinDir TargetName TargetDir)
    GetGameBinDir(GameBinDir)
    get_filename_component(TargetDir "${TargetDir}" ABSOLUTE)
    file(RELATIVE_PATH RelativeDir "${TargetDir}" "${GameBinDir}")
    if(RelativeDir)
        set(RelativeDir "/${RelativeDir}")
    endif()
    set_target_properties(${TargetName} PROPERTIES
            BUILD_WITH_INSTALL_RPATH TRUE
            INSTALL_RPATH "$ORIGIN${RelativeDir}"
            )
endfunction()

#Puts a thirdparty library into the game's bin folder. Those have their own CMake files, which leave it in the build folder.
function (PutInGameBinDir TargetName)
    GetGameBinDir(GameBinDir)
    set_target_properties(${TargetName} PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${GameBinDir}")
    UseGameBinDir(${TargetName} "${GameBinDir}")
endfunction()

#Copies a prebuilt library into the game's bin folder, unless there already is one.
function (CopyToGameBinDir LibraryPath)
    GetGameBinDir(GameBinDir)
    get_filename_component(LibraryName "${LibraryPath}" NAME)
    if(NOT EXISTS "${GameBinDir}/${LibraryName}")
        message(STATUS "Copying ${LibraryName} to ${GameBinDir}")
        file(COPY "${LibraryPath}" DESTINATION "${GameBinDir}")
    endif()
endfunction()
