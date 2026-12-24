package ca.sartorra.scheduler;

import android.app.AlarmManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Build;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.NoSuchFileException;
import java.util.HashSet;
import java.util.Set;

// Turns the reminders written by src/reminders into alarms.
final class Reminders {
    static final String FILE_NAME = "reminders.json";
    static final String TITLE = "title";
    static final String TEXT = "text";

    private static final String PREFERENCES = "reminders";
    private static final String SCHEDULED = "scheduled";

    private Reminders() {}

    // Makes the alarms match the file. Ones already due are left out.
    static synchronized void schedule(Context context) {
        JSONArray reminders = read(context);
        if (reminders == null) {
            return;
        }
        AlarmManager alarms = context.getSystemService(AlarmManager.class);
        SharedPreferences preferences = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
        Set<String> stale = new HashSet<>(preferences.getStringSet(SCHEDULED, new HashSet<>()));
        Set<String> scheduled = new HashSet<>();
        long now = System.currentTimeMillis();

        for (int i = 0; i < reminders.length(); ++i) {
            JSONObject reminder = reminders.optJSONObject(i);
            if (reminder == null) {
                continue;
            }
            String id = reminder.optString("id");
            long at = reminder.optLong("fire_at") * 1000;
            if (id.isEmpty() || at <= now) {
                continue;
            }
            Intent intent = alarmIntent(context, id)
                .putExtra(TITLE, reminder.optString(TITLE))
                .putExtra(TEXT, reminder.optString(TEXT));
            PendingIntent pending = PendingIntent.getBroadcast(context, 0, intent,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S || alarms.canScheduleExactAlarms()) {
                alarms.setExactAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, at, pending);
            } else {
                alarms.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, at, pending);
            }
            scheduled.add(id);
        }

        stale.removeAll(scheduled);
        for (String id : stale) {
            PendingIntent pending = PendingIntent.getBroadcast(context, 0, alarmIntent(context, id),
                PendingIntent.FLAG_NO_CREATE | PendingIntent.FLAG_IMMUTABLE);
            if (pending != null) {
                alarms.cancel(pending);
                pending.cancel();
            }
        }
        preferences.edit().putStringSet(SCHEDULED, scheduled).apply();
    }

    // The data URI is what tells one reminder's alarm from another's.
    private static Intent alarmIntent(Context context, String id) {
        return new Intent(context, ReminderReceiver.class)
            .setData(Uri.fromParts("reminder", id, null));
    }

    // Null if the file can't be used, so that the alarms stay as they are.
    private static JSONArray read(Context context) {
        File file = new File(context.getFilesDir(), FILE_NAME);
        try {
            String text = new String(Files.readAllBytes(file.toPath()), StandardCharsets.UTF_8);
            return new JSONObject(text).optJSONArray("reminders");
        } catch (FileNotFoundException | NoSuchFileException e) {
            return null;
        } catch (IOException | JSONException e) {
            Log.w("slint", "Could not read the reminders: " + e);
            return null;
        }
    }
}
