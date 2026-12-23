import numpy as np
import joblib
from sklearn.ensemble import RandomForestRegressor
from sklearn.linear_model import LinearRegression
from sklearn.metrics import mean_absolute_error, r2_score

# 1. Load the train/test files made by voc_dataset.py
train = np.load("SIMULATED_voc_train.npz")
test = np.load("SIMULATED_voc_test.npz")
X_train, y_train = train["X"], train["y"]
X_test, y_test = test["X"], test["y"]
names = list(train["feature_names"])

print(f"Train: {len(y_train)} samples, VOC {y_train.min():.1f} to {y_train.max():.1f} ppb")
print(f"Test:  {len(y_test)} samples, VOC {y_test.min():.1f} to {y_test.max():.1f} ppb")
outside = ((y_test < y_train.min()) | (y_test > y_train.max())).sum()
if outside:
    print(f"Warning: {outside} test values are outside the training range "
          f"(a random forest cannot predict those)")

# 2. Baseline: always guess the training average
baseline = np.full(len(y_test), y_train.mean())
print(f"\nBaseline (mean):   MAE={mean_absolute_error(y_test, baseline):.3f} ppb")

# 3. Train and compare models
models = {
    "Linear regression": LinearRegression(),
    "Random forest": RandomForestRegressor(n_estimators=300, random_state=42),
}
results = {}
for name, model in models.items():
    model.fit(X_train, y_train) # <- Training the model
    pred = model.predict(X_test) # <- Testing on test data
    mae = mean_absolute_error(y_test, pred)
    results[name] = mae
    print(f"{name:18s} MAE={mae:.3f} ppb  R²={r2_score(y_test, pred):.3f}") # <- Prints the Mean Absolute Error and the R squared values to console.

# 4. Which inputs the random forest relies on
rf = models["Random forest"]
print("\nFeature importance (random forest):")
for n, imp in sorted(zip(names, rf.feature_importances_), key=lambda t: -t[1]):
    if imp > 0.001:
        print(f"  {n:14s} {imp:.3f}")

# 5. Save the best model
best = min(results, key=results.get)
joblib.dump(models[best], "voc_model.pkl")
print(f"\nSaved best model ({best}) to voc_model.pkl")