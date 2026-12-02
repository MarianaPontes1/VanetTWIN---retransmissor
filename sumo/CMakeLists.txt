# Each scenario in this directory has its own main function.
file(GLOB sumo_scenarios CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cc")
foreach(sumo_scenario ${sumo_scenarios})
  get_filename_component(sumo_scenario_name "${sumo_scenario}" NAME_WE)
  build_exec(
    EXECNAME ${sumo_scenario_name}
    EXECNAME_PREFIX scratch_sumo_
    SOURCE_FILES "${sumo_scenario}"
    LIBRARIES_TO_LINK
      ${libapplications} ${libcore} ${libflow-monitor} ${libinternet}
      ${libmobility} ${libnetwork} ${libstats} ${libwifi}
      ${ns3-optional-visualizer-lib}
    EXECUTABLE_DIRECTORY_PATH ${CMAKE_OUTPUT_DIRECTORY}/scratch/sumo/
  )
endforeach()
