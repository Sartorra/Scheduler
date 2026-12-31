package ca.sartorra.scheduler;

import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

// Brings the reminders up to date every so often, whether or not the app is open.
public class SyncJobService extends JobService {
    // The file the Background Sync settings are written to by src/background.
    static final String FILE_NAME = "background_sync.json";

    private static final int JOB_ID = 1;
    private static final int DEFAULT_MINUTES = 60;

    // Schedules or cancels the job to match the settings.
    static void apply(Context context) {
        JobScheduler jobs = context.getSystemService(JobScheduler.class);
        JSONObject settings = read(context);
        if (!settings.optBoolean("enabled", true)) {
            jobs.cancel(JOB_ID);
            return;
        }
        long period = settings.optInt("minutes", DEFAULT_MINUTES) * 60_000L;
        // Scheduling it again would start the wait over.
        JobInfo pending = jobs.getPendingJob(JOB_ID);
        if (pending != null && pending.getIntervalMillis() == period) {
            return;
        }
        jobs.schedule(new JobInfo.Builder(JOB_ID, new ComponentName(context, SyncJobService.class))
            .setPeriodic(period)
            .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY)
            .setPersisted(true)
            .build());
    }

    // Empty, which means the defaults, until the file says otherwise.
    private static JSONObject read(Context context) {
        File file = new File(context.getFilesDir(), FILE_NAME);
        try {
            return new JSONObject(new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8));
        } catch (IOException | JSONException e) {
            return new JSONObject();
        }
    }

    @Override
    public boolean onStartJob(JobParameters parameters) {
        new Thread(() -> {
            try {
                System.loadLibrary("c++_shared");
                System.loadLibrary("scheduler");
                Os.setenv("SCHEDULER_DATA_DIR", getFilesDir().getAbsolutePath(), true);
                sync();
                Reminders.schedule(getApplicationContext());
            } catch (ErrnoException e) {
                Log.w("slint", "Background sync failed: " + e);
            }
            jobFinished(parameters, false);
        }).start();
        return true;
    }

    // The native code can't be interrupted; the next run makes up for a lost one.
    @Override
    public boolean onStopJob(JobParameters parameters) {
        return false;
    }

    private static native void sync();
}
