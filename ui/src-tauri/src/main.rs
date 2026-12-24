#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::path::PathBuf;
use std::process::Command;

fn twincheck_bin() -> PathBuf {
    let exe = if cfg!(windows) { "twincheck.exe" } else { "twincheck" };
    if let Ok(cur) = std::env::current_exe() {
        if let Some(dir) = cur.parent() {
            let beside = dir.join(exe);
            if beside.exists() {
                return beside;
            }
            let in_bin = dir.join("bin").join(exe);
            if in_bin.exists() {
                return in_bin;
            }
            if let Some(contents) = dir.parent() {
                let in_res = contents.join("Resources").join("bin").join(exe);
                if in_res.exists() {
                    return in_res;
                }
            }
        }
    }
    PathBuf::from(exe)
}

#[tauri::command]
async fn pick_zip(app: tauri::AppHandle) -> Option<String> {
    let (tx, rx) = std::sync::mpsc::channel();
    let _ = app.run_on_main_thread(move || {
        let res = rfd::FileDialog::new()
            .add_filter("ZIP archives", &["zip"])
            .pick_file()
            .map(|p| p.display().to_string());
        let _ = tx.send(res);
    });
    tauri::async_runtime::spawn_blocking(move || rx.recv().ok().flatten())
        .await
        .ok()
        .flatten()
}

#[tauri::command]
async fn pick_folder(app: tauri::AppHandle) -> Option<String> {
    let (tx, rx) = std::sync::mpsc::channel();
    let _ = app.run_on_main_thread(move || {
        let res = rfd::FileDialog::new()
            .pick_folder()
            .map(|p| p.display().to_string());
        let _ = tx.send(res);
    });
    tauri::async_runtime::spawn_blocking(move || rx.recv().ok().flatten())
        .await
        .ok()
        .flatten()
}

#[tauri::command]
async fn scan_duplicates(path_a: String, path_b: String) -> Result<String, String> {
    let bin = twincheck_bin();
    let out = tauri::async_runtime::spawn_blocking(move || {
        let mut cmd = Command::new(&bin);
        cmd.args(["--a", &path_a, "--b", &path_b, "--json"]);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000); // CREATE_NO_WINDOW
        }
        cmd.output()
            .map_err(|e| format!("Failed to run {}: {}", bin.display(), e))
    })
    .await
    .map_err(|e| e.to_string())??;

    if !out.status.success() {
        let stderr = String::from_utf8_lossy(&out.stderr);
        return Err(stderr.trim().to_string());
    }
    Ok(String::from_utf8_lossy(&out.stdout).to_string())
}

#[derive(serde::Serialize)]
struct DeleteResult {
    deleted: Vec<String>,
    failed: Vec<String>,
}

#[tauri::command]
async fn delete_files(paths: Vec<String>) -> Result<DeleteResult, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let mut deleted = Vec::new();
        let mut failed = Vec::new();
        for p in paths {
            let path = std::path::Path::new(&p);
            if !path.is_file() {
                failed.push(format!("{}: not a file", p));
                continue;
            }
            match std::fs::remove_file(path) {
                Ok(()) => deleted.push(p),
                Err(e) => failed.push(format!("{}: {}", p, e)),
            }
        }
        Ok(DeleteResult { deleted, failed })
    })
    .await
    .map_err(|e| e.to_string())?
}

fn main() {
    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![pick_zip, pick_folder, scan_duplicates, delete_files])
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
