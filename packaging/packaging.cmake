# Windows installer (NSIS) and portable ZIP, with the Qt and MSVC runtime files.
include(GNUInstallDirs)
install(TARGETS AIAnimationStudio RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/NOTICES.txt docs/USER_MANUAL.md docs/TROUBLESHOOTING.md DESTINATION .)
if(WIN32)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
  include(InstallRequiredSystemLibraries)
  qt_generate_deploy_app_script(TARGET AIAnimationStudio OUTPUT_SCRIPT deploy_script
                                NO_UNSUPPORTED_PLATFORM_ERROR)
  install(SCRIPT ${deploy_script})
  set(CPACK_GENERATOR "NSIS;ZIP")
else()
  set(CPACK_GENERATOR "TGZ")
endif()
set(CPACK_PACKAGE_NAME "AIAnimationStudio")
set(CPACK_PACKAGE_VENDOR "AIAnimationStudio")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_INSTALL_DIRECTORY "AI Animation Studio")
set(CPACK_PACKAGE_EXECUTABLES "AIAnimationStudio" "AI Animation Studio")
set(CPACK_NSIS_EXECUTABLES_DIRECTORY ${CMAKE_INSTALL_BINDIR})
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
set(CPACK_VERBATIM_VARIABLES ON)
set(CPACK_NSIS_MUI_ICON "${CMAKE_SOURCE_DIR}/resources/icons/app.ico")
set(CPACK_NSIS_MUI_UNIICON "${CPACK_NSIS_MUI_ICON}")
# Double-clicking a .animproj file opens it.
set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [==[
  WriteRegStr SHCTX "Software\Classes\.animproj" "" "AIAnimationStudio.Project"
  WriteRegStr SHCTX "Software\Classes\AIAnimationStudio.Project\DefaultIcon" "" "$INSTDIR\bin\AIAnimationStudio.exe,0"
  WriteRegStr SHCTX "Software\Classes\AIAnimationStudio.Project\shell\open\command" "" '"$INSTDIR\bin\AIAnimationStudio.exe" "%1"'
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
]==])
set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [==[
  DeleteRegKey SHCTX "Software\Classes\AIAnimationStudio.Project"
  DeleteRegValue SHCTX "Software\Classes\.animproj" ""
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
]==])
include(CPack)
