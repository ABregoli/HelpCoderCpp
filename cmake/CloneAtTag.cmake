# cmake -DREPO=... -DTAG=... -DCOMMIT=... -DDIR=... -P CloneAtTag.cmake
# Scarica solo l'etichetta richiesta e controlla che indichi il commit previsto. FetchContent, anche con GIT_SHALLOW,
# scaricherebbe l'ultimo commit di ogni ramo: per llama.cpp 450 MB invece di 40.
find_package(Git REQUIRED)
file(REMOVE_RECURSE ${DIR})  # un tentativo interrotto lascia una cartella incompleta
execute_process(COMMAND ${GIT_EXECUTABLE} -c advice.detachedHead=false clone --quiet --depth 1 --single-branch
  --config core.longpaths=true --branch ${TAG} ${REPO} ${DIR} RESULT_VARIABLE failed)
if(failed)
  message(FATAL_ERROR "Download di ${REPO} non riuscito")
endif()
execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse HEAD WORKING_DIRECTORY ${DIR} OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT head STREQUAL COMMIT)
  file(REMOVE_RECURSE ${DIR})
  message(FATAL_ERROR "${REPO} ${TAG}: commit inatteso ${head}")
endif()
