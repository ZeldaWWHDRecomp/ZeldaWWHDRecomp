file(MAKE_DIRECTORY "${WORK}")
execute_process(COMMAND "${JAVAC}" -d "${WORK}"
  "${SOURCE}/android/app/src/main/java/org/wwhdrecomp/wwhd/SessionLease.java"
  "${SOURCE}/android/app/src/main/java/org/wwhdrecomp/wwhd/SafeSaveArchive.java"
  "${SOURCE}/android/app/src/main/java/org/wwhdrecomp/wwhd/TransactionalSaveStore.java"
  "${SOURCE}/android/app/src/main/java/org/wwhdrecomp/wwhd/GameSavePreparation.java"
  "${SOURCE}/android/app/src/main/java/org/wwhdrecomp/wwhd/SaveSession.java"
  "${SOURCE}/runtime/tools/save_session_android_stubs/android/content/Context.java"
  "${SOURCE}/runtime/tools/save_session_android_stubs/android/system/ErrnoException.java"
  "${SOURCE}/runtime/tools/save_session_android_stubs/android/system/OsConstants.java"
  "${SOURCE}/runtime/tools/save_session_android_stubs/android/system/Os.java"
  "${SOURCE}/runtime/tools/save_session_android_stubs/org/wwhdrecomp/wwhd/SyncFolder.java"
  "${SOURCE}/runtime/tools/SaveSessionTest.java"
  "${SOURCE}/runtime/tools/SaveImportTest.java" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Save import Java test compilation failed")
endif()
execute_process(COMMAND "${JAVA}" -ea -cp "${WORK}" org.wwhdrecomp.wwhd.SaveImportTest RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Save import test failed")
endif()

execute_process(COMMAND "${JAVA}" -ea -cp "${WORK}" org.wwhdrecomp.wwhd.SaveSessionTest RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Save session lifecycle test failed")
endif()
