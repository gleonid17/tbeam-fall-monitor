@echo off
rem EPL428: rebuild the datasets and retrain. Output is also saved to results_log.txt
cd /d "%USERPROFILE%\Downloads\fall-detection-iot\fall-detection-iot\ml"
call .venv\Scripts\activate.bat
(
echo ===== build_dataset all =====
python build_dataset.py data/raw data/labels.csv data/windows.npz
echo ===== build_dataset body only =====
python build_dataset.py data/raw data/labels.csv data/windows_body.npz --exclude-sim
echo ===== train: main, split by recording =====
python train.py data/windows.npz out/ 2>&1 | findstr /v "WARNING:tensorflow tf.compat.v1 ^$"
echo ===== train: unseen person Ro =====
python train.py data/windows.npz out_person_Ro/ --holdout-person Ro 2>&1 | findstr /v "WARNING:tensorflow tf.compat.v1 ^$"
echo ===== train: unseen person G =====
python train.py data/windows.npz out_person_G/ --holdout-person G 2>&1 | findstr /v "WARNING:tensorflow tf.compat.v1 ^$"
echo ===== train: body only =====
python train.py data/windows_body.npz out_body/ 2>&1 | findstr /v "WARNING:tensorflow tf.compat.v1 ^$"
) > results_log.txt 2>&1
type results_log.txt
echo.
echo Finished. Results are in results_log.txt in the ml folder.
pause
