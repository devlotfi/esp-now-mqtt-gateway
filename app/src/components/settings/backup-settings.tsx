import { Button, Card, Label, Skeleton, TextArea, toast } from "@heroui/react";
import { useContext } from "react";
import { useTranslation } from "react-i18next";
import { useFormik } from "formik";
import { Save, InfoIcon } from "lucide-react";
import * as yup from "yup";
import { $api } from "../../api/openapi-client";
import { useQueryClient } from "@tanstack/react-query";
import { AuthContext } from "../../context/auth-context";
import CardWithTitle from "../card-with-header";
import { AppContext } from "../../context/app-context";
import type { paths } from "../../__generated__/schema";
import ValidatedTextarea from "../validated-text-area";

export default function BackupSettings() {
  const { t } = useTranslation();
  const { rebootModalState } = useContext(AppContext);
  const { authData } = useContext(AuthContext);
  if (!authData) throw new Error("Missing auth data");
  const queryClient = useQueryClient();

  const configQuery = $api.useQuery("get", "/api/backup", {
    baseUrl: authData.apiUrl,
    headers: {
      Authorization: `Bearer ${authData.token}`,
    },
  });

  const configMutation = $api.useMutation("post", "/api/backup", {
    onSuccess() {
      queryClient.resetQueries({
        queryKey: ["get", "/api/backup"],
      });
      rebootModalState.open();
    },
    onError(error) {
      console.error(error);
      toast(`${t("error")}`, {
        indicator: <InfoIcon />,
        variant: "danger",
      });
    },
  });

  const formik = useFormik({
    enableReinitialize: true,
    initialValues: {
      settings: "",
    },
    validationSchema: yup.object({
      settings: yup.string().required(),
    }),
    onSubmit(values) {
      console.log(values);

      try {
        const settingsObj = JSON.parse(values.settings);

        configMutation.mutate({
          baseUrl: authData.apiUrl,
          headers: {
            Authorization: `Bearer ${authData.token}`,
          },
          body: settingsObj as paths["/api/backup"]["post"]["requestBody"]["content"]["application/json"],
        });
      } catch (error) {
        toast(`${t("error")}`, {
          indicator: <InfoIcon />,
          variant: "danger",
        });
      }
    },
  });

  if (configQuery.isLoading)
    return (
      <Card>
        <Card.Content className="gap-[1rem]">
          <Skeleton className="h-3 w-1/2 rounded-lg" />
          <Skeleton className="h-3 rounded-lg" />
          <Skeleton className="h-3 rounded-lg" />
          <Skeleton className="h-3 rounded-lg" />
        </Card.Content>
      </Card>
    );

  return (
    <CardWithTitle icon="save" title={t("backup")}>
      <form
        onSubmit={formik.handleSubmit}
        className="flex flex-col gap-[0.5rem] p-[1rem]"
      >
        <Label>{t("currentSettings")}</Label>
        <TextArea
          rows={5}
          value={configQuery.data ? JSON.stringify(configQuery.data) : ""}
          readOnly
        />

        <ValidatedTextarea
          formik={formik}
          name="settings"
          labelProps={{ children: t("applySettings") }}
          textareaProps={{
            rows: 4,
          }}
        ></ValidatedTextarea>

        <Button
          fullWidth
          type="submit"
          isPending={configMutation.isPending}
          className="mt-[1rem]"
        >
          {t("saveAndReboot")}
          <Save></Save>
        </Button>
      </form>
    </CardWithTitle>
  );
}
